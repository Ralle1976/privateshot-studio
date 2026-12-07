"""Integration tests for the native C++ inference fixes via bench_eval.exe."""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
BENCH_EXE = REPO_ROOT / "build" / "bench" / "bench_eval.exe"


def _make_tok_tsv(path: Path, lines: list[list[str]]) -> None:
    """Write a synthetic OCR token TSV file with clean non-overlapping geometry."""
    rows: list[str] = []
    for line_idx, words in enumerate(lines):
        x = 40
        y = 40 + line_idx * 36
        for word in words:
            w = max(12, len(word) * 10)
            rows.append(f"{x}\t{y}\t{w}\t14\t{line_idx}\t0\t{word}\n")
            x += w + 6
    path.write_text("".join(rows), encoding="utf-8")


def _make_custom_tsv(path: Path, tokens: list[tuple[int, int, int, int, int, int, str]]) -> None:
    path.write_text(
        "".join(f"{x}\t{y}\t{w}\t{h}\t{line}\t{blk}\t{text}\n" for x, y, w, h, line, blk, text in tokens),
        encoding="utf-8",
    )


def _run_bench_batch(tmp_path: Path, cases: dict[str, str], extra_env: dict[str, str] | None = None) -> tuple[dict[str, dict], str]:
    if not BENCH_EXE.is_file():
        pytest.skip(f"{BENCH_EXE} not built")
    jobs_path = tmp_path / "jobs.tsv"
    job_lines: list[str] = []
    out_paths: dict[str, Path] = {}
    for name, job_spec in cases.items():
        out_p = tmp_path / f"{name}.out.json"
        out_paths[name] = out_p
        job_lines.append(f"{job_spec}\t{out_p}\n")
    jobs_path.write_text("".join(job_lines), encoding="utf-8")
    env = os.environ.copy()
    if extra_env:
        env.update(extra_env)
    res = subprocess.run(
        [str(BENCH_EXE), str(jobs_path)],
        cwd=str(REPO_ROOT),
        env=env,
        capture_output=True,
        text=True,
        encoding="utf-8",
        timeout=60,
        check=False,
    )
    assert res.returncode == 0, f"bench_eval failed ({res.returncode}): {res.stderr}"
    results = {name: json.loads(p.read_text(encoding="utf-8")) for name, p in out_paths.items()}
    return results, res.stderr


@pytest.fixture(scope="module")
def native_results(tmp_path_factory: pytest.TempPathFactory) -> tuple[dict[str, dict], str]:
    tmp = tmp_path_factory.mktemp("native_tok")
    word_cases: dict[str, list[list[str]]] = {
        "card_hyphen": [["Kreditkarte:", "4012-8888-8888-1881"]],
        "card_spaced_valid": [["4012", "8888", "8888", "1881"]],
        "card_spaced_bad_luhn": [["4012", "8888", "8888", "1882"]],
        "card_amex": [["Karte:", "3782", "822463", "10005"]],
        "tax_order_veto": [["Auftrags-Nr.", "66789012345"]],
        "tax_id_labeled": [["Steuer-ID:", "66", "789", "012", "345"]],
        "tax_slash": [["Steuernummer:", "12/345/67890"]],
        "street_single_abbr": [["Hauptstr.", "12"]],
        "street_two_abbr_de": [["Berliner", "Str.", "4a"]],
        "street_two_abbr_en": [["Main", "St.", "10"]],
        "street_no_num": [["Hauptstr."]],
        "email_3tok": [["Kontakt:", "anna.mueller", "@", "acme.de"]],
        "email_2tok": [["Kontakt:", "anna.mueller@", "acme.de"]],
        "iban_lower": [["de89", "3704", "0044", "0532", "0130", "00"]],
        "iban_slashed_zero_fffd": [["DE89", "3704", "0044", "0532", "0130", "\ufffd\ufffd"]],
        "iban_slashed_zero_mixed": [["DE89", "3704", "0044", "0532", "0130", "0\ufffd"]],
        "iban_slashed_zero_oslash": [["DE89", "3704", "0044", "0532", "0130", "\u00f8\u00f8"]],
    }
    specs: dict[str, str] = {}
    for name, lines in word_cases.items():
        tsv = tmp / f"{name}.tsv"
        _make_tok_tsv(tsv, lines)
        specs[name] = f"tok\t{tsv}"

    # 2-up form with H1 'Kundenprofil' heading (matches S4 layout without Stage-1 collapse)
    form_tsv = tmp / "form_2up.tsv"
    _make_custom_tsv(
        form_tsv,
        [
            (41, 129, 99, 16, 0, 0, "Kundenprofil"),
            (40, 181, 56, 10, 1, 0, "Vorname"),
            (212, 183, 46, 10, 1, 1, "Tomasz"),
            (721, 181, 64, 10, 1, 2, "Nachname"),
            (892, 183, 66, 10, 1, 3, "Wisniewski"),
            (41, 231, 32, 10, 2, 0, "Firma"),
            (213, 233, 85, 10, 2, 1, "Beispielhandel"),
            (302, 233, 18, 10, 2, 1, "AG"),
            (721, 231, 98, 10, 2, 2, "Kundennummer"),
            (893, 233, 52, 10, 2, 3, "K-88213"),
            (41, 281, 38, 10, 3, 0, "Straße"),
            (213, 283, 57, 10, 3, 1, "Kirchsteig"),
            (275, 283, 7, 10, 3, 1, "9"),
            (721, 281, 22, 10, 3, 2, "PLZ"),
            (747, 281, 6, 12, 3, 2, "/"),
            (757, 281, 20, 10, 3, 2, "Ort"),
            (893, 283, 39, 10, 3, 3, "23456"),
            (941, 283, 72, 10, 3, 3, "Beispielrode"),
            (41, 331, 87, 10, 4, 0, "Geburtsdatum"),
            (213, 333, 68, 10, 4, 1, "22.05.1983"),
            (41, 381, 29, 10, 5, 0, "IBAN"),
            (213, 383, 31, 10, 5, 1, "DE43"),
        ],
    )
    specs["form_2up"] = f"tok\t{form_tsv}"

    # A word the OCR could not read at all (U+FFFD, the ink token). Measured on the
    # corpus scene S16: Windows.Media.Ocr drops the whole API key word and returns
    # ONE unreadable token - the key then stayed readable in the redacted picture.
    # Behind a label that names a credential the word IS a secret, so it must be
    # redacted; without such a label it must stay untouched (an unreadable line in
    # an unsupported script is content the user wants).
    cred_tsv = tmp / "credential_unreadable.tsv"
    _make_custom_tsv(
        cred_tsv,
        [
            (20, 40, 119, 13, 0, 0, "Artefakt-Schluessel:"),
            (144, 40, 316, 13, 0, 0, "�"),
        ],
    )
    specs["credential_unreadable"] = f"tok\t{cred_tsv}"

    ohne_tsv = tmp / "unreadable_without_label.tsv"
    _make_custom_tsv(
        ohne_tsv,
        [
            (20, 40, 119, 13, 0, 0, "Artefakt-Nummer:"),
            (144, 40, 316, 13, 0, 0, "�"),
        ],
    )
    specs["unreadable_without_label"] = f"tok\t{ohne_tsv}"
    return _run_bench_batch(tmp, specs)


def test_ner_loaded_and_ort_shape_checks_active(native_results: tuple[dict[str, dict], str]) -> None:
    _results, stderr = native_results
    assert "ner_loaded=1" in stderr


def test_card_4x4_variants_and_no_phone_leak(native_results: tuple[dict[str, dict], str]) -> None:
    results, _ = native_results
    for case in ("card_hyphen", "card_spaced_valid", "card_amex"):
        regs = results[case]["regions"]
        assert any(r["type"] == "CREDIT_CARD" and r["action"] == "REDACT" for r in regs), (case, regs)
        assert not any(r["type"] == "PHONE_NUMBER" for r in regs), (case, regs)

    bad_luhn = results["card_spaced_bad_luhn"]["regions"]
    assert any(r["type"] == "CREDIT_CARD" and r["action"] == "REVIEW" for r in bad_luhn), bad_luhn
    assert not any(r["type"] == "PHONE_NUMBER" for r in bad_luhn), bad_luhn


def test_tax_id_label_veto_and_slash_steuernummer(native_results: tuple[dict[str, dict], str]) -> None:
    results, _ = native_results
    vetoed = results["tax_order_veto"]["regions"]
    assert not any(r["type"] == "SSN_TAX_ID" for r in vetoed), vetoed

    for case in ("tax_id_labeled", "tax_slash"):
        regs = results[case]["regions"]
        assert any(r["type"] == "SSN_TAX_ID" and r["action"] == "REDACT" for r in regs), (case, regs)


def test_abbreviated_streets(native_results: tuple[dict[str, dict], str]) -> None:
    results, _ = native_results
    for case in ("street_single_abbr", "street_two_abbr_de", "street_two_abbr_en"):
        regs = results[case]["regions"]
        assert any(r["type"] == "STREET_ADDRESS" and r["action"] == "REDACT" for r in regs), (case, regs)

    no_num = results["street_no_num"]["regions"]
    assert not any(r["type"] == "STREET_ADDRESS" and r["action"] == "REDACT" for r in no_num), no_num


def test_at_split_emails_merged_to_single_redact_region(native_results: tuple[dict[str, dict], str]) -> None:
    results, _ = native_results
    for case in ("email_3tok", "email_2tok"):
        emails = [r for r in results[case]["regions"] if r["type"] == "EMAIL" and r["action"] == "REDACT"]
        assert len(emails) == 1, (case, results[case]["regions"])
        assert "@" in emails[0]["text"] and "acme.de" in emails[0]["text"]


def test_lowercase_iban_detected(native_results: tuple[dict[str, dict], str]) -> None:
    results, _ = native_results
    regs = results["iban_lower"]["regions"]
    assert any(r["type"] == "IBAN_ACCOUNT" and r["action"] == "REDACT" for r in regs), regs


def test_iban_trailing_slashed_zero_recovery(native_results: tuple[dict[str, dict], str]) -> None:
    results, _ = native_results
    cases = {
        "iban_slashed_zero_fffd": "\ufffd\ufffd",
        "iban_slashed_zero_mixed": "0\ufffd",
        "iban_slashed_zero_oslash": "\u00f8\u00f8",
    }
    for case, trailing in cases.items():
        regs = results[case]["regions"]
        ibans = [r for r in regs if r["type"] == "IBAN_ACCOUNT" and r["action"] == "REDACT"]
        assert len(ibans) == 1, (case, regs)
        assert trailing in ibans[0]["text"], (case, ibans[0])
        assert len(ibans[0]["text"].split()) == 6, (case, ibans[0])


def test_2up_form_with_kundenprofil_heading(native_results: tuple[dict[str, dict], str]) -> None:
    results, _ = native_results
    regs = results["form_2up"]["regions"]
    redacted_names = {r["text"] for r in regs if r["type"] == "FULL_NAME" and r["action"] == "REDACT"}
    assert {"Tomasz", "Wisniewski"} <= redacted_names, regs
    assert any(r["type"] == "STREET_ADDRESS" and "23456 Beispielrode" in r["text"] for r in regs), regs


def test_learned_regex_bank_is_bounded_and_guards_long_tokens(tmp_path: Path) -> None:
    heur_path = tmp_path / "heuristics.json"
    overfilled = [f"^SYNTH-{i:04d}-[0-9]{{4}}$" for i in range(300)]
    overfilled.append("^" + "A" * 160 + "$")
    heur_path.write_text(
        json.dumps({"custom_structural_regexes": overfilled, "learned_regexes": []}, indent=2),
        encoding="utf-8",
    )

    tok_tsv = tmp_path / "long_tok.tsv"
    _make_tok_tsv(tok_tsv, [[f"ZX-{i:04d}-9999", "X" * 90] for i in range(3)])
    (tmp_path / "long_tok.tsv.marks").write_text("0\n", encoding="utf-8")

    results, _ = _run_bench_batch(
        tmp_path,
        {
            "cls": f"tok\t{tok_tsv}",
            "learn": f"learn\t{tok_tsv}",
        },
        extra_env={
            "PRIVATESHOT_HEURISTICS_PATH": str(heur_path),
            "PRIVATESHOT_BENCH_LOAD_HEURISTICS": "1",
        },
    )
    assert results["learn"]["ok"] is True
    saved = json.loads(heur_path.read_text(encoding="utf-8"))
    saved_rx = saved.get("custom_structural_regexes", [])
    assert len(saved_rx) <= 256
    assert all(len(rx) <= 128 for rx in saved_rx)
    assert isinstance(results["cls"]["regions"], list)


def test_unreadable_word_behind_a_credential_label_is_redacted(
    native_results: tuple[dict[str, dict], str],
) -> None:
    """A word the OCR dropped must not stay in the clear when a label names it.

    The S16 measurement: Windows.Media.Ocr returned ONE unreadable token for the
    whole API key, so the key stayed readable in the redacted screenshot. Behind a
    credential label the engine knows what the word is and must burn it.
    """
    results, _ = native_results
    regs = results["credential_unreadable"]["regions"]
    assert any(r["type"] == "API_KEY_SECRET" and r["action"] == "REDACT" for r in regs), regs

    # Without the credential label the same unreadable word stays untouched: the
    # engine may not blacken every word it could not read.
    ohne = results["unreadable_without_label"]["regions"]
    assert not any(r["type"] == "API_KEY_SECRET" for r in ohne), ohne
