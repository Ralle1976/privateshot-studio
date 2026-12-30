"""Tests for the ways an image file enters the app.

The editor opens a file the user picks (dialog, command line, "Open with"); the
File Guard decodes PDF pages and mail attachments. All of them go through one
decoder, so an image the guard can read is an image the editor can open. The
native self-test proves every format, the pixel exactness, alpha, EXIF
orientation and every rejection path; the source guards below keep the callers
on that decoder and keep the open path free of traces on disk.
"""

from __future__ import annotations

import subprocess
from pathlib import Path

import pytest

from tests.app_source import app_source

REPO_ROOT = Path(__file__).resolve().parent.parent
EXE = REPO_ROOT / "build" / "PrivateShot.exe"
NATIVE = REPO_ROOT / "src" / "native"

LOAD_SIGNATURE = "bool LoadImageFileIntoEditor("
PICK_SIGNATURE = "bool OpenImageFileIntoEditor("


@pytest.fixture(scope="module")
def image_file_io_output() -> str:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py before pytest)")
    res = subprocess.run(
        [str(EXE), "--test-image-file-io"],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=120,
        check=False,
    )
    assert res.returncode == 0, f"--test-image-file-io failed ({res.returncode}):\n{res.stdout}\n{res.stderr}"
    return res.stdout


def test_native_selftest_reports_all_guarantees(image_file_io_output: str) -> None:
    out = image_file_io_output
    assert "[FAIL]" not in out, out
    required = [
        "supported extensions accepted (case-insensitive, path or bare extension)",
        "unsupported extensions rejected",
        "image size guard",
        "file size guard",
        "test image written as PNG",
        "PNG file decoded with the right size",
        "PNG round trip is pixel exact",
        "stride is width * 4, no padding",
        "alpha test image written",
        "transparent pixels composited over white, alpha forced to 255",
        "BMP decodes pixel exact",
        "TIFF decodes pixel exact",
        "JPEG decodes with the right size and colours",
        "GIF decodes with the right size and colours",
        "EXIF orientation 1-8 turns the pixels correctly",
        "TIFF with orientation tag 6 comes back turned (sides swapped, pixels exact)",
        "JPEG with orientation tag 6 comes back turned",
        "orientation tag 1 (upright) leaves the image as stored",
        "garbage bytes rejected, output empty",
        "null input rejected",
        "the size in a file's header is read without decoding, and a file no reader knows is left alone",
        "a file that claims a picture over the limit is refused before it is decoded",
        "missing file rejected with a reason",
        "unsupported file extension rejected before reading",
        "empty file rejected with a reason",
        "successful decode reports no error text",
        "a WebP that does not decode names the missing decoder as a cause",
        'open dialog filter names every supported type and "Alle Dateien"',
        "image_file_io self-test: all checks passed",
    ]
    missing = [line for line in required if line not in out]
    assert not missing, f"missing image file io guarantees: {missing}"


def test_webp_decodes_with_its_decoder(image_file_io_output: str) -> None:
    """WebP is the one offered format behind an optional part of Windows. Where the part is, the file has to decode."""
    out = image_file_io_output
    if "[SKIP] WebP: this Windows has no WebP decoder" in out:
        pytest.skip("this Windows has no WebP decoder (optional part of the system)")
    assert "WebP decodes pixel exact" in out


def test_a_webp_miss_says_what_windows_answered() -> None:
    """A CI runner is not the Windows on the desk: a red or skipped WebP line carries the platform's answers."""
    body = _body(_source("image_file_io_selftest_webp.cpp"), "int RunWebpChecks(")
    walked = body.index("WalkWebp(kQuadrantWebp, sizeof(kQuadrantWebp), platform);")
    counted = body.index("if (!missing) ++fails;")
    assert walked < body.index("[SKIP] WebP: this Windows has no WebP decoder") < counted
    assert walked < body.index("DescribePlatform(platform)") < counted
    assert "DescribePicture(out, w, h)" in body, "what the decoder handed over belongs on the line"


def _source(name: str) -> str:
    return (NATIVE / name).read_text(encoding="utf-8", errors="replace")


def _body(source: str, signature: str) -> str:
    """The text of one function, up to the closing brace at column 0."""
    return source.split(signature, 1)[1].split("\n}\n", 1)[0]


def test_the_editor_and_the_file_guard_share_one_decoder() -> None:
    """Two decoders drift, and a format one of them refuses loses its redactions."""
    load = _body(app_source(), LOAD_SIGNATURE)
    assert "imgio::DecodeImageFileToBGRA(path, bgra, w, h, &err)" in load
    guard = _source("file_guard_engine.cpp")
    assert "using privateshot::imgio::DecodeImageBytesToBGRA;" in guard
    # Its three decode sites: the self-test round trip, a mail attachment, a PDF page.
    assert guard.count("DecodeImageBytesToBGRA(") == 3, "a decode site stopped using the shared decoder"
    for own in ("DecodeImageViaWic", "CreateDecoderFromStream", "Gdiplus::Bitmap::FromStream"):
        assert own not in guard, f"the guard decodes on its own again: {own}"


def test_every_way_into_the_editor_ends_in_the_same_loader() -> None:
    """The menu, the dialog and the command line must not grow their own open path."""
    main = app_source()
    assert "return LoadImageFileIntoEditor(hwnd, file_buf);" in _body(main, PICK_SIGNATURE)
    assert "LoadImageFileIntoEditor(g_app->hwnd, cli_open_image);" in main
    bare_path = "privateshot::imgio::IsSupportedImageExtension(argv[i])"
    assert bare_path in main, "a bare image path on the command line is no longer recognised"
    assert "if (argv[i][0] != L'-' && cli_open_image.empty() &&" in main


def test_opening_an_image_writes_nothing_to_disk() -> None:
    """A screenshot tool that stores nothing has to stay that way when it reads a file."""
    main = app_source()
    paths = {
        "the loader": _body(main, LOAD_SIGNATURE),
        "the open dialog": _body(main, PICK_SIGNATURE),
    }
    for writer in ("SaveBgraToPng", "CreateFileW", "std::ofstream", "DeleteFileW", "CopyFileW", "MoveFileW"):
        for name, body in paths.items():
            assert writer not in body, f"{name} writes to disk: {writer}"


def test_a_file_that_does_not_decode_leaves_the_editor_untouched() -> None:
    """The pixels are decoded into a scratch buffer; only a complete image replaces the old one."""
    body = _body(app_source(), LOAD_SIGNATURE)
    decode = body.index("if (!imgio::DecodeImageFileToBGRA(path, bgra, w, h, &err)) {")
    zeroed = body.index("InferenceEngine::SecureZeroAndVerify(bgra);", decode)
    returned = body.index("return false;", decode)
    adopted = body.index("g_app->raw_bgra = std::move(bgra);")
    assert zeroed < returned < adopted, "a failed decode must zero its scratch buffer and return before the editor"
    assert body.index("InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);") < adopted, "the old image is not zeroed"


def test_learning_waits_for_the_new_image() -> None:
    """Learning edits are saved to disk as they are applied; a file that does not decode must not save them."""
    body = _body(app_source(), LOAD_SIGNATURE)
    decoded = body.index("if (!imgio::DecodeImageFileToBGRA(path, bgra, w, h, &err)) {")
    adopted = body.index("g_app->raw_bgra = std::move(bgra);")
    assert decoded < body.index("CommitPendingLearning(hwnd, &profile_written);") < adopted
    assert "CommitActiveScreenLearning" not in body, "the loader applies learning edits on its own"


def test_a_failed_open_needs_a_window() -> None:
    """The proofs open a file with no window; a message box there would wait for nobody."""
    body = _body(app_source(), LOAD_SIGNATURE)
    assert "if (IsWindow(hwnd)) MessageBoxW(hwnd, err.c_str()" in body
    assert body.count("MessageBoxW(") == 1


def test_the_open_dialog_leaves_no_trace_outside_the_app() -> None:
    """The recent-files list is shown by other programs; an opened image stays out of it."""
    body = _body(app_source(), PICK_SIGNATURE)
    assert "OFN_DONTADDTORECENT" in body
    assert "OFN_NOCHANGEDIR" in body


def test_the_banner_names_the_file_never_the_path() -> None:
    """The banner is drawn into the window, and windows end up in screenshots and bug reports."""
    body = _body(app_source(), LOAD_SIGNATURE)
    assert 'L"Datei ge\\u00F6ffnet: \\u201E" + name + L"\\u201C' in body
    assert "+ path +" not in body


def test_the_decoder_refuses_oversized_images() -> None:
    """One huge file would take the editor's whole memory budget, so it is refused up front."""
    header = _source("image_file_io.h")
    assert "constexpr int kMaxImageDim = 12000;" in header
    assert "constexpr uint64_t kMaxImagePixels = 64000000ULL;" in header
    assert "constexpr uint64_t kMaxImageFileBytes = 96ULL * 1024ULL * 1024ULL;" in header
    decoder = _source("image_file_io.cpp")
    decode_file = _body(decoder, "bool DecodeImageFileToBGRA(")
    checked = decode_file.index("if (size <= 0 || !IsImageFileSizeAccepted(")
    read = decode_file.index("std::vector<uint8_t> bytes(static_cast<size_t>(size));")
    assert checked < read, "the file size must be known before the file is read into RAM"
    decode_bytes = _body(decoder, "bool DecodeImageBytesToBGRA(")
    assert "if (IsImageSizeAccepted(w, h)) {" in decode_bytes
    # GDI+ decodes a picture as soon as it is asked for one. The size in the file's
    # header refuses a picture over the limits first; a file Windows' own reader
    # does not know reaches GDI+ and is measured after the decode, as before.
    header = _body(decoder, "bool IsImageHeaderSizeAccepted(")
    assert "WicFrame read;" in header, "the size comes from somewhere else than Windows' own reader"
    assert "return !read.Open(data, len) || read.SizeAccepted();" in header, "a file no reader can open is refused"
    gate = 'if (ext_hint != L".webp" && IsImageHeaderSizeAccepted(data, len)) {'
    assert gate in decode_bytes, "a picture is decoded before the size in its header is known"
    assert decode_bytes.index(gate) < decode_bytes.index("Gdiplus::Bitmap::FromStream")
    assert "bool IsImageHeaderSizeAccepted(const uint8_t* data, size_t len);" in _source("image_file_io.h")


def test_the_file_bytes_do_not_outlive_the_decode() -> None:
    """The encoded image is as private as its pixels, so it is zeroed like them."""
    decode_file = _body(_source("image_file_io.cpp"), "bool DecodeImageFileToBGRA(")
    assert "InferenceEngine::SecureZeroAndVerify(bytes);" in decode_file
    assert decode_file.count("InferenceEngine::SecureZeroAndVerify(bytes);") >= 2, "a failed read leaves the bytes"
