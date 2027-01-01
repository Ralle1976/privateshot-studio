"""Tests for files with several pictures in the file guard (block P, docs/SPEC_WALL_GUARD.md).

The decoders of Windows open the first picture of a GIF, a TIFF, a PNG with an
animation or a WebP with motion and say nothing about the rest. The guard reads
that first picture only, so it must not replace such a file or write a copy of
it: the copy would hold one picture, and the original would lose the others.
The native self-test counts real and broken files, then scans three files and
proves that the guard writes nothing over two of them. The source guards keep
the count on the one read under the write guard, on both decode sites, and keep
the gate of the save dialog in front of the write.
"""

from __future__ import annotations

import os
import shutil
import subprocess
from pathlib import Path

import pytest

from tests.app_source import NATIVE, app_source

REPO_ROOT = Path(__file__).resolve().parent.parent
EXE = REPO_ROOT / "build" / "PrivateShot.exe"

ENGINE = (NATIVE / "file_guard_engine.cpp").read_text(encoding="utf-8")
COUNT = (NATIVE / "image_decode_count.cpp").read_text(encoding="utf-8")
COUNT_HEADER = (NATIVE / "image_decode_count.h").read_text(encoding="utf-8")
CATALOG = (NATIVE / "ui_strings.cpp").read_text(encoding="utf-8")
UNIT = (NATIVE / "main_win32.cpp").read_text(encoding="utf-8")
HELP_TEXT = (NATIVE / "win32_cli_devtools.h").read_text(encoding="utf-8")
BUILD = (REPO_ROOT / "build_native.py").read_text(encoding="utf-8")

REQUIRED_LINES = (
    "[PASS] P pictures gif: three pictures, three readings, the largest stands",
    "[PASS] P pictures gif: an endless loop with one picture is one picture",
    "[PASS] P pictures gif: without its trailer the number is not determinable",
    "[PASS] P pictures tiff: two directories are two pictures",
    "[PASS] P pictures tiff: one directory is one ordinary picture",
    "[PASS] P walk tiff: a chain that turns back gives no number",
    "[PASS] P pictures png: block letters inside the picture data count nothing",
    "[PASS] P pictures png: a count of one under two control blocks does not hide the second picture",
    "[PASS] P pictures png: a count of four billion over two control blocks gives no number",
    "[PASS] P pictures png: count block 3 and three control blocks are three",
    "[PASS] P pictures png: a count of zero is not determinable",
    "[PASS] P pictures png: a length over the end of the file gives no number",
    "[PASS] P pictures webp: with a motion block one per picture block",
    "[PASS] P counter robust: 96 files of noise counted in under two seconds",
    "[PASS] P content not name: a GIF that is named .png counts three pictures",
    "[PASS] P scan: three files, each with a finding",
    "[PASS] P no copy: the folder holds the three files before anything is written",
    "[PASS] P refused: nothing written, no path returned",
    "[PASS] P refused: the catalog names the reason",
    "[PASS] P refused: the editor's way too",
    "[PASS] P bytes before = bytes after: no copy, no temp file, the originals untouched",
    "[PASS] P control: a file with one picture gets its copy",
    "[PASS] P over the limit: the file is made",
    "[PASS] P over the limit: an image keeps no number and is never one picture",
    "[PASS] P over the limit: the refusal names the unknown number",
    "[PASS] P over the limit: a file without an image signature is not an image",
)


@pytest.fixture(scope="module")
def guard_output() -> str:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py before pytest)")
    res = subprocess.run(
        [str(EXE), "--test-file-guard"],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=900,
        check=False,
    )
    assert res.returncode == 0, f"--test-file-guard failed ({res.returncode}):\n{res.stdout}\n{res.stderr}"
    return res.stdout + res.stderr


def test_the_self_test_passes_every_check_of_block_p(guard_output: str) -> None:
    assert "[FAIL] P" not in guard_output, "the self-test of block P reported a failure"
    missing = [line for line in REQUIRED_LINES if line not in guard_output]
    assert not missing, f"the self-test of block P did not report: {missing}"


def _image_write_step() -> str:
    """The image branch of the step that writes, up to the branch for PDF and mail."""
    start = ENGINE.index("if (snap.kind == GuardFileKind::IMAGE) {", ENGINE.index("bool FileGuardController::RedactAndReplaceFinding("))
    return ENGINE[start:ENGINE.index("// PDF, MSG, or EML", start)]


def test_the_count_comes_from_the_one_read_under_the_write_guard() -> None:
    step = _image_write_step()
    assert step.count("StreamDocumentPages(") == 1
    assert "ReadFileMetaAndBytes(" not in step and "CountPicturesInFile(" not in step, "no second read of the file"
    rest = step.split("StreamDocumentPages(", 1)[1]
    end = rest.index(");", rest.index("&pictures"))
    call, after = rest[:end], rest[end:]
    assert "&pictures" in call, "the count leaves the stream call"
    callback = call.split("-> bool {", 1)[1]
    gate = "if (!pictures.IsSingle()) return false;"
    assert gate in callback
    assert callback.index(gate) < callback.index("SaveBGRAToImageFile("), "the callback writes nothing before the count is known"
    refusal = "if (!pictures.IsSingle()) {"
    assert refusal in after and "pictures::RefusalText(pictures)" in after
    assert after.index(refusal) < after.index("AtomicReplaceFileWithTimestamps(")
    assert after.index(refusal) < after.index("PublishRedactedCopy(")


def test_both_decode_sites_ask_the_count_before_they_decode() -> None:
    assert ENGINE.count("pictures::CountPictures(") == 2, "the two decode sites, and no third reading"
    stream = ENGINE.split("bool StreamDocumentPages(", 1)[1].split("if (kind == GuardFileKind::PDF)", 1)[0]
    assert stream.count("DecodeImageBytesToBGRA(") == 1
    assert stream.index("pictures::CountPictures(raw_bytes.data(), raw_bytes.size())") < stream.index("DecodeImageBytesToBGRA(")
    assert "out_pictures" in stream
    mail = ENGINE.split("} else if (vp.kind_tag == 1) {", 1)[1].split("} else if (vp.kind_tag == 2) {", 1)[0]
    assert mail.index("pictures::CountPictures(att.data.data(), att.data.size())") < mail.index("DecodeImageBytesToBGRA(")
    # The pictures behind the first one are never checked: they count as such, and the export cannot carry them.
    assert "not_checked += count.total - 1;" in mail
    assert "incomplete = true;" in mail


def test_the_count_reads_blocks_and_never_a_pixel() -> None:
    for decoder_call in ("LockBits", "CopyPixels", "GetFrame(", "DecodeImage"):
        assert decoder_call not in COUNT, f"the count must not decode: {decoder_call}"
    # The signature decides, and an unknown number is 0, never 1.
    assert "Format Sniff(" in COUNT
    assert "if (c.own_walk <= 0) return c;" in COUNT
    assert "bool IsSingle() const { return is_image && total == 1; }" in COUNT_HEADER
    # Over the limit of the file read only the signature is read: no count from the head of a file.
    file_read = COUNT.split("bool CountPicturesInFile(", 1)[1]
    assert "size.QuadPart <= 512LL * 1024 * 1024" in file_read
    assert file_read.count("CountPictures(bytes.data(), bytes.size())") == 1
    assert file_read.index("complete && !whole") < file_read.index("CountPictures(bytes.data(), bytes.size())")
    assert "out.is_image = Sniff(bytes.data(), bytes.size()) != Format::None;" in file_read
    # The counter's own buffer of the save dialog is zeroed on the one way out, after the count.
    zero = "RtlSecureZeroMemory(bytes.data(), bytes.size());"
    assert file_read.count(zero) == 1
    assert file_read.index("CountPictures(bytes.data(), bytes.size())") < file_read.index(zero) < file_read.index("return complete;")


def test_the_save_dialog_refuses_before_it_writes() -> None:
    shell = app_source()
    start = shell.index("if (GetSaveFileNameW(&ofn)) {", shell.index("} else if (id == ID_BTN_SAVE && has_img) {"))
    block = shell[start:shell.index("int new_rx = 0;", start)]
    assert "CountPicturesInFile(file_buf, target_pictures)" in block
    assert "!target_pictures.IsSingle()" in block
    assert "RefusalText(target_pictures)" in block
    assert "return;" in block
    # Fail-closed: a target that cannot be counted at all is refused like one with several pictures.
    assert "(!privateshot::pictures::CountPicturesInFile(file_buf, target_pictures) ||" in block
    assert "target_pictures.is_image && !target_pictures.IsSingle()" in block
    # A new name is no target: the count asks only a file that exists.
    assert block.index("GetFileAttributesW(file_buf) != INVALID_FILE_ATTRIBUTES") < block.index("CountPicturesInFile(file_buf, target_pictures)")
    # Before the learning step is committed and before the picture is written.
    assert start < shell.index("CommitUserLearningAndSave(", start)
    assert start < shell.index("v2::SaveBgraToPng(exported", start)


def test_the_refusal_is_catalog_text_in_both_languages() -> None:
    assert "Diese Datei hat {0} Bilder." in CATALOG
    assert "This file has {0} pictures." in CATALOG
    assert "ist nicht bestimmbar" in CATALOG and "cannot be determined" in CATALOG
    assert "ui::Str(ui::UiKey::GuardMultiPictureCount" in COUNT and "ui::Str(ui::UiKey::GuardMultiPictureUnknown" in COUNT


def test_the_count_and_its_self_test_are_built_in() -> None:
    for stem in ("image_decode_count", "file_guard_multipicture_selftest", "file_guard_multipicture_selftest_count"):
        assert f'"{stem}"' in BUILD, f"{stem}.cpp is not compiled"
    branch = UNIT.split('wcscmp(argv[i], L"--test-file-guard") == 0', 1)[1].split("Unknown option", 1)[0]
    assert "RunFileGuardPictureCountSelfTest()" in branch
    assert branch.index("RunFileGuardSelfTest()") < branch.index("RunFileGuardPictureCountSelfTest()")
    assert "--test-file-guard               Run file guard self-tests (with the picture count of block P)" in HELP_TEXT


COUNT_SOURCES = (
    "image_decode_count.cpp",
    "ui_strings.cpp",
    "file_guard_multipicture_selftest_count.cpp",
)
# The checks of the count itself, before the file guard comes into play: every line up to the
# first one of the file part, plus the storm line it does not name.
FIRST_FILE_LINE = "[PASS] P content not name: a GIF that is named .png counts three pictures"
COUNT_LINES = (
    *REQUIRED_LINES[: REQUIRED_LINES.index(FIRST_FILE_LINE)],
    "[PASS] P counter robust: an 8 MB block storm counts one picture in under two seconds",
)


def test_count_selftest_built_here(tmp_path: Path) -> None:
    """The count's checks, read on whatever host has a C++ compiler and no Windows.

    Without Windows the two readers answer 0, so every number comes from the
    own walk; the walks are the part of the count that runs on every node.
    """
    if os.name == "nt":
        pytest.skip("on Windows the built PrivateShot.exe runs these checks")
    compiler = shutil.which("g++") or shutil.which("clang++")
    if compiler is None:
        pytest.skip("no C++ compiler on this host")
    exe = tmp_path / "picture_count_check"
    sources = [str(NATIVE / name) for name in COUNT_SOURCES]
    sources.append(str(REPO_ROOT / "tests" / "native" / "picture_count_check_main.cpp"))
    build = subprocess.run(
        [compiler, "-std=c++17", "-O1", f"-I{NATIVE}", *sources, "-o", str(exe)],
        capture_output=True,
        text=True,
        timeout=600,
        check=False,
    )
    assert build.returncode == 0, f"the count's checks do not build:\n{build.stderr}"
    run = subprocess.run(
        [str(exe)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=600,
        check=False,
    )
    out = run.stdout + run.stderr
    assert run.returncode == 0 and "[FAIL] P" not in out, out
    missing = [line for line in COUNT_LINES if line not in out]
    assert not missing, f"the count's checks did not report: {missing}"
    # The readers are not there: the own walk alone carried the numbers.
    assert "[INFO] P readings gif: own 3, GDI+ 0, WIC 0" in out, out
    assert "[INFO] P readings tiff: own 2, GDI+ 0, WIC 0" in out, out
