"""The LFM3 self-test must tell the truth about the layer it measured.

`--test-lfm-native` judges the optional d1-2B-ONNX model. A build without that
model runs the embedded contrastive fallback instead - a different layer with a
different measure. Before the guard of this test the self-test compared the
fallback's candidates against the LFM3 expectations and printed a quality
failure ("Native LFM3 classification mismatch") for a model that was never
installed. The guard holds three things: the skip happens when the model files
are absent, a present but unloadable model still fails loudly, and the model
lookup stays the single one in the inference engine.
"""
from __future__ import annotations

from tests.app_source import NATIVE

CLI = (NATIVE / "win32_cli_devtools.h").read_text(encoding="utf-8")
INFERENCE = (NATIVE / "privateshot_inference.cpp").read_text(encoding="utf-8")
HEADER = (NATIVE / "privateshot_inference.h").read_text(encoding="utf-8")


def _self_test() -> str:
    return CLI.split("int RunNativeLfmTest() {", 1)[1].split("\nint RunDevDiagCli(", 1)[0]


def test_the_self_test_skips_when_the_optional_model_is_absent() -> None:
    body = _self_test()
    assert "if (!InferenceEngine::HasLocalD1ModelFiles())" in body
    skip = body.split("if (!InferenceEngine::HasLocalD1ModelFiles())", 1)[1]
    assert "[SKIP]" in skip, "the missing model must be named as a skip, not as a failure"
    assert "return 0;" in skip, "a skipped self-test does not fail the caller"
    # The skip comes before the candidates are judged: the fallback layer has no LFM3 measure.
    assert body.index("HasLocalD1ModelFiles") < body.index("Native LFM3 classification mismatch")


def test_a_present_but_unloadable_model_still_fails_loudly() -> None:
    body = _self_test()
    assert "if (!rep.used_d1_2b_onnx)" in body
    loud = body.split("if (!rep.used_d1_2b_onnx)", 1)[1]
    assert "[FAIL]" in loud
    assert "return 5;" in loud, "a broken install is a failure, not a skip"


def test_the_model_lookup_stays_the_single_one_of_the_engine() -> None:
    assert "static bool HasLocalD1ModelFiles();" in HEADER
    assert "bool InferenceEngine::HasLocalD1ModelFiles()" in INFERENCE
    # The engine owns the candidate paths; a second list in the CLI would drift from it.
    assert "FindLocalD1ModelDir" not in CLI
    assert "GetFileAttributesW" not in CLI, "the CLI must not look for the model on its own"
