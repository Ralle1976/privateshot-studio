"""Block N8 for the learning pack: a pack that is foreign or changed is refused
on the way the dialog and the switch use, and the profile on disk stays as it was.

The way is one function of the engine (`MergeKnowledgePackFile`), the refusal is
one validator. The self-test of the shipped binary sends seven refused packs
through that way and reads the profile back after each, and an eighth whose save
fails: refused at the end, the judgement as it was (CI runs it). These tests read
the source: where the validator stands, and what the self-test measures.
"""
from __future__ import annotations

import re
from pathlib import Path

from tests.app_source import NATIVE

ROOT = Path(__file__).resolve().parents[1]
ENGINE = (NATIVE / "privateshot_inference.cpp").read_text(encoding="utf-8")
STATS_H = (NATIVE / "privateshot_inference.h").read_text(encoding="utf-8")
PART = (NATIVE / "win32_knowledge_pack_reject.h").read_text(encoding="utf-8")
CALLER = (NATIVE / "win32_cli_devtools.h").read_text(encoding="utf-8")
UNIT = (NATIVE / "main_win32.cpp").read_text(encoding="utf-8")
BUILD = (ROOT / "build_native.py").read_text(encoding="utf-8")

MERGE_HEAD = "bool InferenceEngine::MergeKnowledgePackFile("
VALIDATE_HEAD = "bool ParseAndValidateKnowledgePackJson("
TEST_HEAD = "int RunKnowledgePackRejectTest() {"
REFUSE_HEAD = (
    "const auto refuse = [&](const char* name, const std::string& text, bool write_file, "
    "const char* reason = nullptr) {"
)
UNWRITABLE_HEAD = "        // A pack that passes, and a profile that cannot be written:"
APPLY_HEAD = "    void ApplyKnowledgePackMerge(const ParsedKnowledgePack& pack, bool is_startup_seed, int& out_new_regexes) {\n"
# Every member a merge moves. The list is held against the merge (test_every_member_a_merge_moves_goes_back).
MOVED = {
    "s1_prior_w", "s1_delta_w", "s1_grad_sq", "ner_sensitivity_bias", "adj_gap_multiplier", "min_name_letters",
    "auto_promote_ambiguous_initials", "auto_promote_honorific_single", "auto_promote_truncated", "auto_promote_wide_gap",
    "applied_seed_version", "seed_knowledge_active", "loaded_s1_dim", "custom_structural_regexes",
}

REFUSED = (
    "a pack with the keyed hashes of another installation",
    "a pack whose format was renamed",
    "a pack with a weight past its bounds",
    "a pack with a rule that carries four digits",
    "a pack with a way to a share behind two forward slashes",
    "a pack with a way to a share whose slashes stand escaped",
    "a pack with words added after it",
    "an empty file",
    "a file that is not there",
)
KEYED_FIELDS = ("learned_name_hashes", "hash_key_dpapi")


def _block(source: str, head: str, tail: str) -> str:
    assert head in source, f"the block is gone or was renamed: {head.strip()[:70]}"
    return source.split(head, 1)[1].split(tail, 1)[0]


def _merge() -> str:
    return _block(ENGINE, MERGE_HEAD, "\n}\n")


def _test() -> str:
    return _block(PART, TEST_HEAD, "\n} // namespace")


def test_the_import_way_holds_the_pack_before_it_merges() -> None:
    merge = _merge()
    verdict = "if (!ParseAndValidateKnowledgePackJson(content, parsed, out_report)) {\n        return false;\n    }"
    assert verdict in merge, "the import way merges without the verdict of the validator"
    assert merge.index(verdict) < merge.index("ApplyKnowledgePackMerge(parsed, false, new_rx)") < merge.index("SaveHeuristics()")
    assert merge.count("ApplyKnowledgePackMerge(") == 1 and merge.count("SaveHeuristics()") == 1, "a second way around the verdict"


def test_the_validator_takes_no_keyed_field() -> None:
    validate = _block(ENGINE, VALIDATE_HEAD, "\n}\n")
    scan = _block(validate, "static const char* kForbiddenSubstrings[] = {", "};")
    for field in KEYED_FIELDS:
        assert f'"{field}"' in scan, f"the validator lets {field} through"
    assert validate.index("kForbiddenSubstrings") < validate.index("size_t pos = 0;\n    const size_t len = json_text.size();"), "a keyed field is read before it is refused"


def test_the_validator_names_a_way_to_a_share_as_a_path() -> None:
    validate = _block(ENGINE, VALIDATE_HEAD, "\n}\n")
    # Two backslashes once the JSON escaping is undone are four in the text, wherever they stand: a
    # value, an element of an array, the middle of a sentence. Bound to what follows a colon, the
    # rule knew a share behind a key only.
    assert r'static const std::regex re_unc_path(R"(\\\\\\\\)");' in validate
    assert "std::regex_search(json_text, re_unc_path)" in validate
    # Two forward slashes are that way too, as Win32 takes it - as they stand or with the slash
    # escaped, a backslash before it in the text. The second way was the first one again until
    # the counter-audit of the acceptance measured the rule on the escaped form: an escaped slash
    # is a slash in the grammar, so one backslash is `//` twice. The mirror of the seed carries
    # the rule one to one (tests/test_pack_path_rules.py).
    assert r'static const std::regex re_unc_fwd_path(R"(//|\\/)");' in validate
    assert r'(//|\/)' not in validate, "one backslash is // twice; a share written escaped goes through"
    assert "std::regex_search(json_text, re_unc_fwd_path)" in validate


def test_the_export_writes_no_keyed_field() -> None:
    export = _block(ENGINE, "std::string SerializeKnowledgePack(float seed_confidence) const {", "\n    }\n")
    for field in KEYED_FIELDS:
        assert field not in export, f"the export writes {field}"


def test_the_self_test_sends_every_refused_pack_through_the_import_way() -> None:
    test = _test()
    wrapper = _block(test, REFUSE_HEAD, "\n        };\n")
    assert "eng.MergeKnowledgePackFile(files[kTry], rep, true)" in wrapper, "a refused pack does not take the import way"
    # The fourth is the pack whose profile cannot be written: it has to change two variables around the call.
    assert test.count("eng.MergeKnowledgePackFile(") == 4, "a merge in the self-test takes a way around the wrapper, or one was added"
    for name in REFUSED:
        assert f'refuse("{name}"' in test, f"the self-test no longer refuses: {name}"
    assert test.count('refuse("') == len(REFUSED), "a refused pack was added without its row here"
    # The two ways of a share name their reason. An unknown key is refused without the path rule
    # as well, so only the reason tells that the rule did it.
    assert test.count(', true, "absolute filesystem path");') == 2
    assert "(reason == nullptr || rep.error.find(reason) != std::string::npos)" in wrapper


def test_the_profile_is_read_back_after_every_refused_try() -> None:
    wrapper = _block(_test(), REFUSE_HEAD, "\n        };\n")
    verdict = "!merged && !rep.ok && !rep.error.empty() && PackBytes(files[kProfile]) == profile_before &&"
    assert verdict in wrapper, "a refused try no longer proves its message, or the profile"
    assert "SameLearning(eng.GetHeuristicsStats(), before)" in wrapper, "the numbers of the profile are no longer compared"
    assert "const std::string why = merged ? \"it was merged\" : rep.error;" in wrapper, "a refusal without its reason passes"


def test_an_import_whose_profile_cannot_be_written_leaves_the_judgement_as_it_was() -> None:
    """The wall (block N): an import that is not taken leaves the learning file and the judgement as
    they were. A merge whose save failed used to stay in memory while the dialog reported a refusal."""
    merge = _merge()
    applied = _block(ENGINE, APPLY_HEAD, "\n    }\n")
    written = set(re.findall(r"^\s+(\w+)(?:\[j\])? = ", applied, flags=re.MULTILINE))
    written |= set(re.findall(r"^\s+(\w+)\.push_back\(", applied, flags=re.MULTILINE))
    written -= {"out_new_regexes"}  # the count the merge reports, no member
    assert written == MOVED, f"the merge moves other members than the import puts back: {sorted(written ^ MOVED)}"
    taken = merge.split("std::lock_guard<std::mutex> heur_lock(impl_->heur_mu);", 1)[1].split("ApplyKnowledgePackMerge(parsed, false, new_rx)", 1)[0]
    after_apply = merge.split("impl_->ApplyKnowledgePackMerge(parsed, false, new_rx);", 1)[1]
    refused, kept = after_apply.split("if (save_after && !impl_->SaveHeuristics()) {", 1)[1].split("return false;", 1)
    left_out = [member for member in sorted(MOVED) if f"impl_->{member}" not in taken or f"impl_->{member}" not in refused]
    assert not left_out, f"an import whose save fails leaves moved: {left_out}"
    # The refusal is said with a reason; the count of the judgement moves only with the import.
    assert "Nothing changed." in refused and "++impl_->judgement_generation;" in kept, "an import that was not taken moves the count of the judgement"


def test_the_count_of_the_judgement_moves_where_the_judgement_moves() -> None:
    """Five places change the learned judgement - a learning step, a reset, a merged pack, the IP
    layer, the start of the engine's resources. The first three move the count before the save, so
    the file guard reads its files again after a step whose profile could not be written too
    (block N9); the two that save nothing move it where the judgement changes."""
    bumps = re.findall(r"^\s*\+\+impl_->judgement_generation;\n", ENGINE, flags=re.MULTILINE)
    assert len(bumps) == 5, "the count of the judgement moves in another place, or not in all five"
    commit = _block(ENGINE, "bool InferenceEngine::CommitUserLearningAndSave(\n    const std::vector<PS_Region>& initial_regions,", "\n}\n")
    assert "if (any_user_diff || changed) {\n        ++impl_->s1_commit_count;\n" in commit
    assert commit.index("++impl_->judgement_generation;") < commit.index("out_rules_updated = impl_->SaveHeuristics();")
    reset = _block(ENGINE, "bool InferenceEngine::ResetHeuristics() {\n", "\n}\n")
    assert reset.index("++impl_->judgement_generation;") < reset.index("return impl_->SaveHeuristics();")
    # A dismissal that is forgotten is a change too: the count of the learning step moves with it.
    assert "if (impl_->safe_dismiss_counts.erase(h) > 0) changed = true;" in commit
    # The layer alone, when a caller switches it without the mask; and the start, once the seed
    # and the profile are one judgement - before, a watcher that read under the other layer or
    # before the start kept what it read.
    ip_layer = _block(ENGINE, "void InferenceEngine::SetIpProtectionEnabled(bool enabled) {\n", "\n}\n")
    assert "if (impl_->ip_protection_enabled.exchange(enabled) != enabled) {\n        ++impl_->judgement_generation;" in ip_layer
    start = _block(ENGINE, "bool InferenceEngine::InitializeFromEmbeddedResources(int intra_op_threads, bool load_user_heuristics) {\n", "\n}\n")
    assert start.index("impl_->ApplyKnowledgePackMerge(active_seed, true, new_seed_rx);") < start.index("++impl_->judgement_generation;")
    assert start.index("++impl_->judgement_generation;") < start.index("LoadEmbeddedResource(IDR_GLINER_ONNX")
    # One atomic load, no lock: the live thread of the guard asks it (tests/test_guard_own_output.py).
    assert "std::atomic<uint64_t> judgement_generation{1};" in ENGINE
    # One atomic load, no lock: the live thread of the guard asks it. Declared in the header, defined
    # where Impl is known: a native self-test compiles the header by itself (tests/test_scroll_capture.py).
    assert "uint64_t JudgementGeneration() const;" in STATS_H
    assert "uint64_t InferenceEngine::JudgementGeneration() const { return impl_ ? impl_->judgement_generation.load() : 0; }" in ENGINE


def test_the_control_that_writes_comes_before_the_refused_packs() -> None:
    # "The profile as it was" says nothing about a way that never writes: the control writes.
    test = _test()
    control = "check(merged && rep.ok && PackBytes(files[kProfile]) != as_saved,"
    assert control in test and "if (profile_before.empty()) return give_up(" in test
    assert test.index(control) < test.index(REFUSE_HEAD), "the control comes after the refused packs"


def test_the_limit_is_measured_not_hidden() -> None:
    # The pack has no checksum and no origin: a change inside its bounds is a valid pack. The wall
    # says so (block N); this line fails when that changes, so the wall is never behind the program.
    test = _test()
    limit = _block(test, "        // The limit, measured:", "\n        }\n")
    assert 'PackNumberSet(t, "\\"ner_sensitivity_bias\\": ", "-0.04");' in limit
    assert "check(merged && rep.ok," in limit, "a pack changed inside its bounds is refused now: the wall text is behind the program"
    assert "the pack has no checksum and no origin (wall N, known limit)" in limit


def test_the_self_test_measures_an_import_whose_profile_cannot_be_written() -> None:
    # Under %APPDATA% a profile of a user lies where a folder takes one, and the profile the
    # variable names is a folder - written beside, it cannot take the folder's place: the save is
    # not given way, and that profile is read back as it was. Before, both places stood where no
    # folder is, and the way was open elsewhere.
    test = _test()
    block = _block(test, UNWRITABLE_HEAD, "\n        }\n")
    assert "SetEnvironmentVariableW(kProfileVariable, users_dir.c_str());" in block
    assert "env_set(kAppdataVariable, users);" in block, "%APPDATA% of the self-test is not the folder that holds the profile of a user"
    assert "if (!PackBytesWrite(users_profile, sentinel))" in block, "no profile of a user lies under %APPDATA%"
    assert block.index("SetEnvironmentVariableW(kProfileVariable, files[kProfile].c_str());") < block.index("PackBytes(files[kProfile]) == profile_before")
    assert "SameLearning(eng.GetHeuristicsStats(), before) && eng.JudgementGeneration() == generation;" in block
    theirs = "const bool theirs = PackBytes(users_profile) == sentinel;"
    assert theirs in block, "the profile of a user under %APPDATA% is not read back"
    assert block.index("const bool merged = eng.MergeKnowledgePackFile(") < block.index(theirs) < block.index("DeleteFileW(users_profile.c_str());"), (
        "the profile of a user is read before the try, or taken away before it is read"
    )
    # The same pack merges once the profile can be written: what refused before was the unwritable profile alone.
    assert test.index(UNWRITABLE_HEAD) < test.index("        // The limit, measured:")


def test_a_profile_from_elsewhere_loses_its_keyed_hashes() -> None:
    test = _test()
    elsewhere = _block(test, "    // The keyed part of a profile never travels:", "\n    cleanup();\n")
    assert '\\"hash_key_dpapi\\": \\""' in elsewhere and "const std::string foreign_key(128, 'a');" in elsewhere
    verdict = "st.learned_name_hash_count == 0 && st.learned_safe_hash_count == 0"
    assert verdict in elsewhere and "InitializeFromEmbeddedResources(4, true)" in elsewhere, "the profile is not opened the way a start opens it"
    # The start alone writes nothing, so "the key is gone" held while the foreign key still stood in
    # the file. A save is what would carry the key on: one is brought about, and the saved file is read.
    step = "const bool saved = learn_and_save(eng);"
    assert step in elsewhere and elsewhere.index(verdict) < elsewhere.index(step), "the numbers are read after the step, or the step is gone"
    assert "check(saved && after != elsewhere," in elsewhere, "the step not saving passes as a dropped key"
    assert "const bool key_gone = after != elsewhere && after.find(foreign_key) == std::string::npos;" in elsewhere


def test_every_field_of_the_stats_is_compared() -> None:
    """The comparison judged twelve of the fields: a refused pack that had moved one of the promote
    flags or a single adapter weight would have passed as "as it was". The list is the header's."""
    fields = re.findall(
        r"^\s+(?:bool|int|float|std::vector<std::string>) (\w+)(?: = [^;]+)?;$",
        _block(STATS_H, "struct PS_HeuristicsStats {\n", "\n};"),
        flags=re.MULTILINE,
    )
    assert len(fields) > 12, "the stats of the header are not read"
    same = _block(PART, "bool SameLearning(const PS_HeuristicsStats& a, const PS_HeuristicsStats& b) {\n", "\n}\n")
    left_out = [field for field in fields if f"a.{field} ==" not in same or f"b.{field}" not in same]
    assert not left_out, f"SameLearning leaves out: {left_out}"


def test_one_learning_step_writes_both_profiles() -> None:
    # Both blocks that need a written profile take the same step, so the second cannot learn
    # something else than the first.
    test = _test()
    assert test.count("eng.CommitUserLearningAndSave(") == 1 and test.count("eng.ClassifyTokens(") == 1
    assert test.count("if (!learn_and_save(eng)) return give_up(") == 1


def test_the_unit_includes_the_part_before_its_caller() -> None:
    assert UNIT.index('#include "win32_knowledge_pack_reject.h"') < UNIT.index('#include "win32_cli_devtools.h"')
    caller = _block(CALLER, "int RunKnowledgePackTest() {", "\n}\n")
    assert caller.index("const int rejected = RunKnowledgePackRejectTest();") < caller.index("cleanup();\n    if (rejected != 0) return rejected;")
    assert "refused packs leave the profile as it was (N8)" in caller, "the pass line does not say what was measured"


def test_the_build_runs_the_knowledge_pack_self_test() -> None:
    assert BUILD.count('"--test-knowledge-pack"') == 1, "the build step does not run it"
