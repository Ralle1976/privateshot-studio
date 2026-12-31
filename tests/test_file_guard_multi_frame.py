"""Regression and mutation guards for #65: the File Guard reads every picture of a multi-frame image.

A multi-page TIFF, an animated GIF or WebP carries several pictures. The guard took a file for one page and
read the first picture only: a finding on the second picture was neither found nor counted as not checked,
and the redacted copy lost every picture but the first. Every picture is a page now, the way every page of
a PDF is - in a folder and as a mail attachment. Pictures beyond the page limit and pictures that do not
decode are counted as not checked. A file with several pictures leaves as a PDF copy, never in place of the
original. The native self-tests prove it on Windows (`--test-image-file-io`, `--test-file-guard`); the
guards below keep the source on that path.
"""

from __future__ import annotations

import re
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
NATIVE = ROOT / "src" / "native"


def _source(name: str) -> str:
    return (NATIVE / name).read_text(encoding="utf-8", errors="replace")


def _block(text: str, start: str, end: str) -> str:
    """The text from one marker up to the next one after it."""
    assert start in text, start
    return text.split(start, 1)[1].split(end, 1)[0]


SOURCES = (
    "file_guard_engine.cpp", "file_guard_ui.cpp", "image_decode.cpp", "image_file_io.cpp",
    "image_file_io.h", "image_decode.h", "ui_strings.cpp",
)


def _sources() -> dict[str, str]:
    return {name: _source(name) for name in SOURCES}


def _image_stream(srcs: dict[str, str]) -> str:
    return _block(srcs["file_guard_engine.cpp"], "    if (kind == GuardFileKind::IMAGE) {\n", "    if (kind == GuardFileKind::PDF) {\n")


def _check_image_stream(srcs: dict[str, str]) -> None:
    stream = _image_stream(srcs)
    assert "besitzt nur 1 Seite" not in srcs["file_guard_engine.cpp"], "the guard takes a file for one page again"
    counted = "ReadFrameCount(raw_bytes.data(), raw_bytes.size(), raw_frames)"
    assert counted in stream
    decode = "DecodeImageBytesToBGRA(raw_bytes.data(), raw_bytes.size(), ext, bgra, w, h, p)"
    assert decode in stream
    assert stream.index(counted) < stream.index(decode), "a picture is decoded before the file's pictures are counted"
    assert "const int total_frames = std::min(raw_frames, kMaxPdfPagesToScan);" in stream
    assert "*out_pages_not_checked = raw_frames - total_frames" in stream and "*out_incomplete = true" in stream
    assert "for (int p = p_start; p < p_end; ++p) {" in stream
    assert "on_page(p, total_frames, label, bgra, w, h)" in stream, "the pages are not handed over by their number"
    failed = _block(stream, "if (!dec_ok) {\n", "continue;\n")
    assert "if (p == 0) {" in failed and "++(*out_pages_not_checked);" in failed and "*out_incomplete = true" in failed, (
        "a later picture that does not decode is a page nobody checked - it has to be counted"
    )
    assert stream.rstrip().endswith("InferenceEngine::SecureZeroAndVerify(raw_bytes);\n        return true;\n    }"), (
        "the file's bytes outlive the pictures read from them"
    )
    label = _block(stream, 'std::wstring label = L"Bild";', "bool cont = on_page(")
    assert "if (total_frames > 1) {" in label and "std::to_wstring(p + 1)" in label and "std::to_wstring(total_frames)" in label


def _check_mail_attachments(srcs: dict[str, str]) -> None:
    mail = _block(srcs["file_guard_engine.cpp"], "    // MSG or EML\n", "// Unified Streaming Page Provider" if False else "\n}\n")
    assert "int att_frame = 0;" in mail
    image_att = _block(mail, "if (IsImageAttachmentExt(att.ext_low)) {\n", "} else if (att.ext_low == L\".pdf\") {\n")
    assert "(void)ReadFrameCount(att.data.data(), att.data.size(), frames);" in image_att
    assert "vp.att_frame = fr;" in image_att and "attachment_label(att.file_name, fr + 1, frames)" in image_att
    assert "not_checked += frames - carried;" in image_att, "pictures beyond the page limit are not counted"
    pdf_att = _block(mail, "} else if (att.ext_low == L\".pdf\") {\n", "    if (ai < doc.attachments.size()) {\n")
    assert "attachment_label(att.file_name, sp + 1, sub_cnt)" in pdf_att
    assert "bgra, w, h, vp.att_frame);" in mail, "the attachment page does not say which of its pictures it is"


def _check_export(srcs: dict[str, str]) -> None:
    export = _block(srcs["file_guard_engine.cpp"], "bool FileGuardController::RedactAndReplaceFinding(\n", "\n}\n")
    multi = "const bool multi_frame = (snap.kind == GuardFileKind::IMAGE && snap.total_pages > 1);"
    assert multi in export
    refused = "if (asks_in_place && multi_frame) {\n        out_error = ui::Str(ui::UiKey::GuardMultiFrameNotReplaced);\n        return false;"
    assert refused in export, "replace mode is not refused for a file with several pictures"
    assert "const bool wants_in_place = asks_in_place && !multi_frame;" in export
    assert "if (snap.kind == GuardFileKind::IMAGE && !multi_frame) {" in export, "a file with several pictures is written as one picture again"
    assert export.index(refused) < export.index("if (snap.kind == GuardFileKind::IMAGE && !multi_frame) {")


def _check_confirmation(srcs: dict[str, str]) -> None:
    confirm = _block(srcs["file_guard_ui.cpp"], "bool FileGuardView::ConfirmRedactAction(\n", "\n}\n")
    assert "const bool multi_frame = (f.kind == GuardFileKind::IMAGE && f.total_pages > 1);" in confirm
    assert "privateshot::ui::UiKey::GuardMultiFrameNote" in confirm, "the user is not told that the copy is a PDF"
    assert "if (replace_mode && !truncated && !multi_frame) {" in confirm, "the replace dialog is asked for a file with several pictures"
    # The last "force_copy = true" is the one before the copy dialog; the first stands in the mail branch.
    assert confirm.index("if (replace_mode && !truncated && !multi_frame) {") < confirm.rindex("force_copy = true;") < confirm.index("Kopie jetzt erstellen?")
    assert r'(pictures_note.empty() ? std::wstring() : (L"\n\n" + pictures_note))' in confirm


def _check_scan_pages(srcs: dict[str, str]) -> None:
    engine = srcs["file_guard_engine.cpp"]
    scan = _block(engine, "std::vector<GuardPageHit> page_hits;\n", "GuardFinding cand;\n")
    tiny = _block(scan, "if (kind == GuardFileKind::IMAGE && IsTinyIconOrThumbnailDimensions(w, h)) {\n", "                }\n")
    assert "skipped_tiny_image = true;\n                    return true;" in tiny, "a tiny first picture ends the walk and hides every picture after it"
    assert "if (!ok_stream || (skipped_tiny_image && page_hits.empty()) || (cancel_flag && cancel_flag->load())) {" in scan


def _check_decoder(srcs: dict[str, str]) -> None:
    decode = srcs["image_decode.cpp"]
    assert "SUCCEEDED(decoder->GetFrameCount(&frames)) && frames > 0" in _block(decode, "    bool Open(const uint8_t* data, size_t len) {\n", "    }\n")
    assert "index < frames && SUCCEEDED(decoder->GetFrame(index, &frame)) && frame && SUCCEEDED(frame->GetSize(&w, &h))" in decode
    assert "bool ReadFrameCount(const uint8_t* data, size_t len, int& out_frames)" in srcs["image_decode.h"]
    way_in = _block(srcs["image_file_io.cpp"], "bool DecodeImageBytesToBGRA(\n", "\n}\n")
    gate = "if (!IsImageHeaderSizeAccepted(data, len, frame)) return false;"
    assert gate in way_in and way_in.index(gate) < way_in.index("DecodeImageViaGdiplus") < way_in.index("DecodeImageViaWic")
    assert "if (frame == 0 && ext_hint != L\".webp\" && DecodeImageViaGdiplus(data, len, out_bgra, out_w, out_h)) return true;" in way_in, (
        "GDI+ is asked for a picture after the first; it reads a file, never one picture in it"
    )
    assert "return DecodeImageViaWic(data, len, out_bgra, out_w, out_h, frame);" in way_in
    verdict = _block(srcs["image_file_io.cpp"], "bool IsImageHeaderSizeAccepted(const uint8_t* data, size_t len, int frame) {\n", "\n}\n")
    assert "if (!ReadFrameSize(data, len, w, h, frame)) return false;" in verdict, "the size is read of the first picture only"


CHECKS = (
    _check_image_stream, _check_mail_attachments, _check_export, _check_confirmation, _check_scan_pages, _check_decoder,
)


@pytest.mark.parametrize("check", CHECKS, ids=lambda c: c.__name__.lstrip("_"))
def test_the_guard_reads_every_picture_of_a_file(check) -> None:
    check(_sources())


MUTATIONS = [
    ("file_guard_engine.cpp", "const bool dec_ok = DecodeImageBytesToBGRA(raw_bytes.data(), raw_bytes.size(), ext, bgra, w, h, p);",
     "const bool dec_ok = DecodeImageBytesToBGRA(raw_bytes.data(), raw_bytes.size(), ext, bgra, w, h, 0);"),
    ("file_guard_engine.cpp", "                if (out_pages_not_checked) ++(*out_pages_not_checked);\n", ""),
    ("file_guard_engine.cpp", "            (void)ReadFrameCount(att.data.data(), att.data.size(), frames);\n", ""),
    ("file_guard_engine.cpp", "    if (asks_in_place && multi_frame) {\n", "    if (false && asks_in_place && multi_frame) {\n"),
    ("file_guard_engine.cpp", "    if (snap.kind == GuardFileKind::IMAGE && !multi_frame) {\n", "    if (snap.kind == GuardFileKind::IMAGE) {\n"),
    ("file_guard_engine.cpp", "                    skipped_tiny_image = true;\n                    return true;\n", "                    skipped_tiny_image = true;\n                    return false;\n"),
    ("file_guard_ui.cpp", "    if (replace_mode && !truncated && !multi_frame) {\n", "    if (replace_mode && !truncated) {\n"),
    ("image_file_io.cpp", "    if (frame == 0 && ext_hint != L\".webp\" && DecodeImageViaGdiplus(", "    if (ext_hint != L\".webp\" && DecodeImageViaGdiplus("),
    ("image_file_io.cpp", "    if (!IsImageHeaderSizeAccepted(data, len, frame)) return false;\n", "    if (!IsImageHeaderSizeAccepted(data, len, 0)) return false;\n"),
]


@pytest.mark.parametrize(("filename", "old", "new"), MUTATIONS, ids=[str(i) for i in range(len(MUTATIONS))])
def test_a_step_back_to_the_first_picture_only_is_caught(filename: str, old: str, new: str) -> None:
    srcs = _sources()
    assert old in srcs[filename], old
    srcs[filename] = srcs[filename].replace(old, new, 1)
    with pytest.raises(AssertionError):
        for check in CHECKS:
            check(srcs)


def test_the_note_on_several_pictures_says_what_the_copy_is() -> None:
    from tests.test_ui_string_catalog import rows

    catalog = {key: (german, english) for german, english, key in rows()}
    for key in ("GuardMultiFrameNote", "GuardMultiFrameNotReplaced"):
        german, english = catalog[key]
        assert german and english, key
        assert "pdf" in german.lower() and "pdf" in english.lower(), key
    assert "{0}" in catalog["GuardMultiFrameNote"][0] and "{0}" in catalog["GuardMultiFrameNote"][1]
    assert catalog["GuardMultiFrameNote"][0].count("{") == 1
    assert "nicht ersetzt" in catalog["GuardMultiFrameNotReplaced"][0].lower()


def test_the_native_self_tests_carry_the_multi_frame_checks() -> None:
    engine = _source("file_guard_engine.cpp")
    io = _source("image_file_io_selftest.cpp")
    for needle in (
        'L"zwei_seiten.tif"', 'L"anfrage_mit_tif.eml"', "tif_f.total_pages == 2", "mail_f.total_pages == 3",
        "tif_f.pages[0].regions.empty()", "!tif_f.pages[1].regions.empty()", "!mail_f.pages[2].regions.empty()",
        "err.find(not_replaced) != std::wstring::npos", "tif_copy_pages != 2 || mail_copy_pages != 3", "copy_clean",
    ):
        assert needle in engine, needle
    passes = re.findall(r'\[PASS\] multi-frame images: [a-z ;]+', engine)
    assert len(passes) == 1, passes
    for line in (
        "a two-page TIFF counts as two pictures, read without decoding",
        "the second picture of a two-page TIFF decodes pixel exact",
        "the second frame of an animated GIF decodes, and is black",
        "a later picture that claims a size over the limit is refused before it is decoded",
    ):
        assert line in io, line
        assert (ROOT / "tests" / "test_image_file_io.py").read_text(encoding="utf-8").count('"%s",' % line) == 1, line


def test_the_docs_say_a_file_with_several_pictures_is_a_page_per_picture() -> None:
    for rel, phrase in (
        ("README.md", "a multi-page TIFF or an animated GIF is a page per picture"),
        ("README.de.md", "ein Bild pro Seite"),
        ("PrivateShot_Hilfe.html", "ein Bild pro Seite"),
        ("docs/wiki/Anleitung-Deutsch.md", "ein Bild pro Seite"),
        ("docs/wiki/Architecture-and-Code-Map.md", "a page per picture"),
        ("docs/wiki/Security-and-GDPR-Verification.md", "a page per picture"),
        ("ARCHITECTURE_NOTE.md", "Mehrbildige Dateien sind ein Bild pro Seite"),
        ("docs/ACCEPTANCE_TESTS.md", "[PASS] multi-frame images:"),
        ("docs/wiki/Security-and-GDPR-Verification.md", "[PASS] multi-frame images:"),
    ):
        assert phrase in (ROOT / rel).read_text(encoding="utf-8"), f"{rel} does not say it: {phrase!r}"
