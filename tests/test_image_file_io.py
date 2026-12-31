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
        "the size in a file's header is read without decoding",
        "a file no reader knows is refused before a decoder decodes it",
        "a metafile dressed as a PNG, which GDI+ alone decodes, is refused before a decoder decodes it",
        "a file that claims a picture over the limit is refused before it is decoded",
        "a GIF whose canvas is over the limit is refused before it is decoded",
        "a two-page TIFF counts as two pictures, read without decoding",
        "an ordinary picture counts as one; a file no reader knows has no count",
        "the first picture of a two-page TIFF is the one the editor opens",
        "the second picture of a two-page TIFF decodes pixel exact",
        "a picture the file does not carry is refused, output empty",
        "an animated GIF counts as two pictures",
        "the first frame of an animated GIF is white",
        "the second frame of an animated GIF decodes, and is black",
        "a later picture that claims a size over the limit is refused before it is decoded",
        "a later picture within the limits decodes",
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
    # GDI+ decodes a picture as soon as it is asked for one. The size in the file's
    # header refuses a picture over the limits first, and a file Windows' own
    # reader does not know is refused as well: it would reach GDI+ unchecked.
    decode_bytes = _body(decoder, "bool DecodeImageBytesToBGRA(")
    gate = "if (!IsImageHeaderSizeAccepted(data, len, frame)) return false;"
    assert gate in decode_bytes, "a picture is decoded before the size in its header is known"
    assert decode_bytes.index(gate) < decode_bytes.index("DecodeImageViaGdiplus")
    assert decode_bytes.index(gate) < decode_bytes.index("DecodeImageViaWic")
    verdict = _body(decoder, "bool IsImageHeaderSizeAccepted(")
    assert "if (!ReadFrameSize(data, len, w, h, frame)) return false;" in verdict
    assert "if (!IsImageSizeAccepted(w, h)) return false;" in verdict
    assert "bool IsImageHeaderSizeAccepted(const uint8_t* data, size_t len, int frame = 0);" in _source("image_file_io.h")


def test_a_file_no_reader_can_open_is_refused() -> None:
    """GDI+ takes a file without asking and lays out the whole picture at once.

    A file Windows' own reader does not open carries no size that could be
    checked, so it never reaches a decoder.
    """
    verdict = _body(_source("image_file_io.cpp"), "bool IsImageHeaderSizeAccepted(")
    assert "if (!ReadFrameSize(data, len, w, h, frame)) return false;" in verdict, (
        "a file no reader can open is not refused"
    )
    decode = _body(_source("image_file_io.cpp"), "bool DecodeImageBytesToBGRA(")
    gate = "if (!IsImageHeaderSizeAccepted(data, len, frame)) return false;"
    assert gate in decode
    assert decode.index(gate) < decode.index("DecodeImageViaGdiplus"), "GDI+ decodes a file no reader knows"
    assert decode.index(gate) < decode.index("DecodeImageViaWic"), "the WIC way in runs after a refusal"


def test_a_gif_is_measured_by_its_canvas() -> None:
    """The frame a reader opens is only a piece of the canvas a GIF describes.

    The picture is as large as the canvas, so the canvas is what the limits
    are measured against.
    """
    canvas = _body(_source("image_decode.cpp"), "bool ReadGifCanvasSize(")
    assert "data[6]" in canvas and "data[9]" in canvas, "the logical screen descriptor is not read"
    verdict = _body(_source("image_file_io.cpp"), "bool IsImageHeaderSizeAccepted(")
    assert "ReadGifCanvasSize(data, len, canvas_w, canvas_h)" in verdict
    assert "IsImageSizeAccepted(canvas_w, canvas_h)" in verdict
    assert verdict.index("IsImageSizeAccepted(canvas_w, canvas_h)") < verdict.index("return true;"), (
        "the canvas is checked after the verdict is given"
    )


def test_the_decoders_live_in_their_own_unit() -> None:
    """The way into a file and the decoders are two things: the file decides, the decoder decodes."""
    decoder = _source("image_file_io.cpp")
    assert "DecodeImageViaGdiplus(data, len, out_bgra, out_w, out_h)" in decoder
    assert "DecodeImageViaWic(data, len, out_bgra, out_w, out_h, frame)" in decoder
    assert "Gdiplus::Bitmap::FromStream" not in decoder, "the GDI+ decode is back in the file's way in"
    assert "Gdiplus::Bitmap::FromStream" in _source("image_decode.cpp")
    # The public header of the module stays as it was: the header check keeps
    # its name and its place.
    assert "bool IsImageHeaderSizeAccepted(const uint8_t* data, size_t len, int frame = 0);" in _source("image_file_io.h")
    assert "bool IsImageHeaderSizeAccepted(const uint8_t* data, size_t len, int frame = 0);" not in _source("image_decode.h")


def test_no_caller_reaches_a_decoder_around_the_header_check() -> None:
    """The decoders stand behind one way in. A caller that asks one of them directly skips the size in the header."""
    way_in = _body(_source("image_file_io.cpp"), "bool DecodeImageBytesToBGRA(")
    gate = "if (!IsImageHeaderSizeAccepted(data, len, frame)) return false;"
    for decoder in ("DecodeImageViaGdiplus(", "DecodeImageViaWic("):
        assert way_in.count(decoder) == 1
        assert way_in.index(gate) < way_in.index(decoder)
        for path in sorted(NATIVE.iterdir()):
            if path.suffix not in (".cpp", ".h") or path.name in ("image_decode.cpp", "image_decode.h", "image_file_io.cpp"):
                continue
            # The self-test asks GDI+ alone once, on a metafile it drew itself, to show what the check keeps out.
            allowed = 1 if path.name == "image_file_io_selftest.cpp" and decoder == "DecodeImageViaGdiplus(" else 0
            calls = path.read_text(encoding="utf-8", errors="replace").count(decoder)
            assert calls == allowed, f"{path.name} reaches {decoder.rstrip('(')} around the header check"


def test_the_file_bytes_do_not_outlive_the_decode() -> None:
    """The encoded image is as private as its pixels, so it is zeroed like them."""
    decode_file = _body(_source("image_file_io.cpp"), "bool DecodeImageFileToBGRA(")
    assert "InferenceEngine::SecureZeroAndVerify(bytes);" in decode_file
    assert decode_file.count("InferenceEngine::SecureZeroAndVerify(bytes);") >= 2, "a failed read leaves the bytes"
