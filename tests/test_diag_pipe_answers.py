"""Block N7 for the diagnostic pipe: an answer carries coordinates, confidence
values and file names - no recognized text, no picture, no path.

The rule itself is C++ (`src/native/diag_pipe_answer.h`). The server holds every
answer against it before the answer leaves the process, and the self-test of the
shipped binary holds the answers of its run against it (CI runs it). These tests
read the source: which keys an answer writes, and where the rule is applied.
"""
from __future__ import annotations

import re
from pathlib import Path

from tests.app_source import NATIVE

ROOT = Path(__file__).resolve().parents[1]
PIPE = (NATIVE / "diag_pipe.cpp").read_text(encoding="utf-8")
RULE = (NATIVE / "diag_pipe_answer.h").read_text(encoding="utf-8")
BUILD = (ROOT / "build_native.py").read_text(encoding="utf-8")

# Every key an answer may name. A new one fails here until it is allowed on purpose;
# a key of this set that is gone fails too, so the list stays the truth.
ANSWER_KEYS = {
    "action", "active_tab", "block_id", "confidence", "current_file", "data_type", "deleted", "editor", "error",
    "excluded_folder_names", "file_name", "file_size", "files_checked", "files_flagged", "filter_mode",
    "filter_mode_id", "findings", "from_live_watch", "guard_page", "guard_progress", "guard_uid", "h",
    "handled_requests", "hard_pii_count", "has_doc_keywords", "has_hard_pii", "has_image", "has_whole_file_context",
    "height", "id", "ignored", "img_h", "img_w", "kind", "line_id", "live_watching", "name_count", "ok", "op",
    "open", "page", "page_index", "page_label", "pages", "pid", "pipe", "png_saved", "redact_count", "regions",
    "replaced", "returned", "review_count", "scanning", "status", "summary", "tokens", "total", "total_pages",
    "total_redact", "total_review", "uid", "version", "w", "watched_root_names", "width", "x", "y",
}

FORBIDDEN_KEYS = ("text", "reason", "file_path", "current_path", "watched_roots", "excluded_folders", "out_png", "path")
REQUEST_HEAD = "    std::string ProcessRequestJson(const std::string& raw_req) {"
TOKENS_HEAD = "void AppendTokensJson(std::ostringstream& oss, const std::vector<PS_Token>& tokens) {"
REGIONS_HEAD = "void AppendRegionsJson(std::ostringstream& oss, const std::vector<PS_Region>& regions) {"
_KEY = re.compile(r'\\"([a-z_]+)\\":')


def _block(source: str, head: str, tail: str) -> str:
    assert head in source, f"the block is gone or was renamed: {head.strip()[:70]}"
    return source.split(head, 1)[1].split(tail, 1)[0]


def _answers() -> str:
    return _block(PIPE, TOKENS_HEAD, "\n}\n") + _block(PIPE, REGIONS_HEAD, "\n}\n") + _block(PIPE, REQUEST_HEAD, "\n};\n")


def test_every_key_of_an_answer_is_on_the_list() -> None:
    keys = set(_KEY.findall(_answers()))
    assert keys == ANSWER_KEYS, f"new: {sorted(keys - ANSWER_KEYS)}, gone: {sorted(ANSWER_KEYS - keys)}"


def test_no_answer_writes_text_reason_or_a_path() -> None:
    answers = _answers()
    for key in FORBIDDEN_KEYS:
        assert f'\\"{key}\\":' not in answers, f"an answer still names {key}"
    assert "t.text" not in _block(PIPE, TOKENS_HEAD, "\n}\n")
    regions = _block(PIPE, REGIONS_HEAD, "\n}\n")
    assert "r.text" not in regions and "r.reason" not in regions


def test_names_in_an_answer_are_leaf_names() -> None:
    request = _block(PIPE, REQUEST_HEAD, "\n};\n")
    lines = request.splitlines()
    # current_file flat and inside guard_progress, then the roots and the excluded folders.
    assert sum(1 for line in lines if '\\"current_file\\":' in line) == 2
    assert sum(1 for line in lines if "JsonEscapeWide(LeafName(" in line) == 4
    for full in ("JsonEscapeWide(gp.current_path)", "JsonEscapeWide(roots[i])", "JsonEscapeWide(excluded[i])"):
        assert full not in request, "a path is written as it is"


def test_the_server_holds_every_answer_against_the_rule() -> None:
    loop = _block(PIPE, "    void ServerLoop(HANDLE hFirstPipe) {", "\n    }\n")
    assert loop.count("ProcessRequestJson(raw_req)") == 1, "an answer takes a way around the rule"
    assert loop.index("ProcessRequestJson(raw_req)") < loop.index("AnswerCarriesContent(resp)") < loop.index("WritePipeAllOverlapped(")
    assert "answer_blocked" in loop


def test_the_rule_names_a_field_a_path_and_a_picture() -> None:
    for key in FORBIDDEN_KEYS:
        assert f'"{key}"' in RULE, f"the rule does not know the field {key}"
    # Either separator after a drive letter - one letter, so a scheme of the web is none - and two
    # backslashes wherever they stand once decoded; the pipe's own name is the one way that is none.
    assert "'/' || answer[i + 1] == '\\\\'" in RULE, "the rule does not know a drive with a forward slash"
    assert "(i < 2 || !letter(answer[i - 2]))" in RULE, "the rule takes a scheme of the web for a drive"
    assert 'static const std::string kDouble = "' + "\\" * 8 + '";' in RULE, "the rule does not know a way to a share"
    own_way = '".' + "\\" * 4 + "pipe" + "\\" * 4 + '"'
    assert f"static const std::string kOwnWay = {own_way};" in RULE, "the rule takes the pipe's own name for a way"
    # Two forward slashes are that way too, as Win32 takes it; a scheme that names them is no path
    # - the two of the web only: any other one names a share, a device or a host.
    assert 'static const char* const kForwardWays[] = {"//", "\\\\/\\\\/"};' in RULE, "the rule does not know a share with forward slashes"
    assert "if (at == 0 || answer[at - 1] != ':') return \"path\";" in RULE, "the rule takes a bare share for clean"
    assert "const std::string scheme = answer.substr(start, at - 1 - start);" in RULE, "the rule does not read the scheme"
    assert 'if (scheme != "http" && scheme != "https") return "path";' in RULE, "the rule lets any scheme name a share"
    for signature in ("iVBORw0KGgo", "\\x89PNG", "/9j/", "\\xFF\\xD8\\xFF", "RIFF", "WEBP", "UklGR"):
        assert signature in RULE, f"the rule does not know the picture signature {signature}"


def test_the_self_test_sends_every_request_through_the_rule() -> None:
    test = _block(PIPE, "int RunDiagPipeSelfTest() {", "\n} // namespace diag")
    # The one plain send lies inside the checked wrapper; every request goes through it.
    wrapper = _block(test, "auto send_checked = [&](const std::string& req, std::string& resp) -> bool {", "\n    };\n")
    assert "SendPipeClientLine(pipe_name, " in wrapper and "AnswerCarriesContent(resp)" in wrapper
    assert test.count("SendPipeClientLine(pipe_name, ") == 1
    assert test.count("send_checked(") == 9, "a request of the self-test skips the rule, or one was added without the rule"
    for needle in ('"Markus Weber"', '"DE89370400440532013000"', "tmp_escaped", "root_escaped"):
        assert needle in test, f"the self-test no longer looks for {needle}"
    assert "resp.find(word)" in wrapper and "tmp_escaped) != std::string::npos" in wrapper


def test_the_rule_is_proven_on_answers_that_carry_each_thing() -> None:
    # A rule that answered "clean" for everything would pass the run above; these do not.
    test = _block(PIPE, "int RunDiagPipeSelfTest() {", "\n} // namespace diag")
    for row in (
        r'rule_names("{\"tokens\":[{\"text\":\"x\"}]}", "text")',
        r'rule_names("{\"file_path\":\"a.txt\"}", "file_path")',
        r'rule_names("{\"error\":\"open C:\\\\a.txt failed\"}", "path")',
        r'rule_names("{\"error\":\"open C:/a.txt failed\"}", "path")',
        r'rule_names("{\"current_file\":\"\\\\\\\\fileserver/share/a.png\"}", "path")',
        r'rule_names("{\"roots\":[\"\\\\\\\\srv\\\\share\"]}", "path")',
        r'rule_names("{\"error\":\"cannot reach \\\\\\\\srv\\\\share\"}", "path")',
        r'rule_names("{\"current_file\":\"//fileserver/share/a.png\"}", "path")',
        r'rule_names("{\"error\":\"cannot reach \\/\\/srv\\/share\"}", "path")',
        r'rule_names("{\"current_file\":\"smb://fileserver/share/a.png\"}", "path")',
        r'rule_names("{\"error\":\"cannot reach file://fileserver/share\"}", "path")',
        r'rule_names("{\"x\":\"\\\\\\\\.\\\\PhysicalDrive0\"}", "path")',
        r'rule_names("{\"png\":\"iVBORw0KGgoAAA\"}", "picture")',
        r'rule_names("{\"png\":\"/9j/4AAQ\"}", "picture")',
        r'rule_names("{\"raw\":\"\x89PNG\"}", "picture")',
        r'rule_names("{\"raw\":\"RIFF4WEBP\"}", "picture")',
    ):
        assert row in test, f"the rule is not proven on {row}"
    # And on answers that carry none: the pipe's own name, and a scheme of the web in both of its schemes.
    assert 'AnswerCarriesContent("{\\"error\\":\\"see https://example.invalid/x for more\\"}") != nullptr' in test
    assert 'AnswerCarriesContent("{\\"error\\":\\"see http://example.invalid/x for more\\"}") != nullptr' in test
    assert "cleanup_all(28)" in test
    assert "answers carry no text, picture or path" in test


def test_the_build_runs_the_pipe_self_test() -> None:
    assert BUILD.count('"--test-diag-pipe"') == 1, "the build step does not run it"
