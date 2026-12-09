"""Real-app capture corpus scenes (issue #5 corpus half): rendering, registration and leak gate.

Runs everywhere the repo's ONNX models are present: the scenes render through the corpus
drawing backends (GDI on Windows, PIL stand-ins elsewhere), and the gate burns through the
real Python companion write path before re-reading the file with the ONNX front-end.
"""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))
if str(ROOT / "benchmarks") not in sys.path:
    sys.path.insert(0, str(ROOT / "benchmarks"))

from app_capture_detector_axis import (
    classifier_fuer,
    detektor_achse,
)
from app_capture_gatentechnik import (
    ENTFERNT,
    LECK,
    UNLESBAR,
    ZWEIFEL,
    erwartete_normen,
    norm,
)
from app_capture_leak_suite import SZENEN
from app_capture_schreib_achse import lesbare_worte, lesen, pruefe_szene

from benchmarks.testkorpus import apps_leak, bilder
from benchmarks.testkorpus.daten import SCHLUESSEL, Erwartungen
from src.pipeline.ocr_engine import Stage1LayoutOCREngine

MODELS = ROOT / "models"


class _PassZweiLeer:
    """Pass II stub: available and empty, so these gate tests exercise the exact match
    and the pixel gate. Pass II's own logic lives in tests/test_mbert_pass.py."""

    verfuegbar = True

    def pruefe(self, zeilen, bekannte_formen):
        return {"verfuegbar": True, "leaks": [], "funde": []}


@pytest.fixture(scope="module")
def engine() -> Stage1LayoutOCREngine:
    return Stage1LayoutOCREngine(MODELS, intra_op_threads=8)


def test_scenes_registered_in_corpus():
    registriert = {name: funktion.__name__ for _, name, funktion in bilder.BILDER}
    for name, funktion in SZENEN.items():
        assert registriert.get(name) == funktion.__name__, f"{name} fehlt in benchmarks/testkorpus/bilder.py"
    assert registriert.get("C6_Kreditrechner.png") == apps_leak.c6_kreditrechner.__name__


def test_all_scenes_render_with_inventory(tmp_path: Path):
    inventar = {
        "S16_IDE_Terminal_Build.png": 3,
        "S17_Banking_Webportal.png": 5,
        # 8 items plus the two names that sit INSIDE a file name of the file list.
        "S18_Cloud_Freigabe_Dialog.png": 10,
        "S19_Messenger_Zitat.png": 9,
        "S20_Dokument_Ansicht_Kommentare.png": 4,
        # Three secrets, each one sitting behind its label word.
        "S21_Zugangsdialog.png": 3,
        "C6_Kreditrechner.png": 0,
    }
    for name, erwartet_mindestens in inventar.items():
        erw = Erwartungen()
        funktion = dict(SZENEN).get(name, apps_leak.c6_kreditrechner)
        funktion(erw, tmp_path, name)
        assert (tmp_path / name).is_file(), f"{name} wurde nicht gerendert"
        assert len(erw.dateien[name]) == erwartet_mindestens, f"{name}: ERWARTET-Zahl gedriftet"
        normen = erwartete_normen(erw.dateien[name])
        if erwartet_mindestens:
            assert normen, f"{name}: keine pruefbaren Normen"


def test_terminal_scene_gate_covers_read_items(engine, tmp_path: Path):
    bericht = pruefe_szene("S16_IDE_Terminal_Build.png", SZENEN["S16_IDE_Terminal_Build.png"],
                           MODELS, tmp_path, engine, mbert=_PassZweiLeer())
    assert bericht["status"] in ("PASS", "PARTIAL"), bericht
    assert bericht["gelesen_vor"] > 0, "Positivkontrolle leer: Frontend liest die Szene nicht"
    assert bericht["ram_genullt"] is True
    assert (tmp_path / bericht["ausgabe"]).is_file()
    if bericht["status"] == "PARTIAL":
        assert bericht["ungedeckt"], "PARTIAL ohne Liste ungelesener Items"


def test_gate_marks_partially_read_scenes_as_partial(engine, tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    from src.pipeline.ocr_engine import OCRToken

    name_token = OCRToken(token_id=0, text="Maximilian", x=205, y=484, w=83, h=11,
                          confidence=1.0, line_id=0, block_id=0)
    lese_aufrufe = {"n": 0}

    def _lesen(png, _engine):
        lese_aufrufe["n"] += 1
        return [name_token] if lese_aufrufe["n"] == 1 else []

    monkeypatch.setattr(sys.modules["app_capture_schreib_achse"], "lesen", _lesen)
    bericht = pruefe_szene("S16_IDE_Terminal_Build.png", SZENEN["S16_IDE_Terminal_Build.png"],
                           MODELS, tmp_path, engine, mbert=_PassZweiLeer())
    assert bericht["status"] == "PARTIAL", bericht
    assert bericht["gelesen_vor"] == 1
    # The name is read only by its first word: the surname "von Bergmann" stays
    # uncovered - the gate may not certify a name as removed whose second word
    # it never saw. Mailbox and Artefakt-Schluessel remain unread as well.
    assert len(bericht["ungedeckt"]) == 3, "Name, Mailbox und Artefakt-Schluessel bleiben ungelesen"
    assert "Maximilian von Bergmann" in bericht["ungedeckt"]
    assert bericht["ram_genullt"] is True


def test_gate_fails_without_burn(engine, tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    monkeypatch.setattr(sys.modules["app_capture_schreib_achse"], "brenn_regionen",
                        lambda tokens, normen, typen=None: [])
    bericht = pruefe_szene("S16_IDE_Terminal_Build.png", SZENEN["S16_IDE_Terminal_Build.png"],
                           MODELS, tmp_path, engine, mbert=_PassZweiLeer())
    assert bericht["status"] == "FAIL"
    assert bericht["leaks"], "gate accepted an unredacted export"


def test_readback_normalization_matches(engine, tmp_path: Path):
    erw = Erwartungen()
    SZENEN["S16_IDE_Terminal_Build.png"](erw, tmp_path, "S16_IDE_Terminal_Build.png")
    normen = erwartete_normen(erw.dateien["S16_IDE_Terminal_Build.png"])
    assert norm("Maximilian") in normen
    tokens = lesen(tmp_path / "S16_IDE_Terminal_Build.png", engine)
    assert tokens, "OCR ohne Tokens"
    worte = lesbare_worte(tokens, normen)
    assert all(norm(w) in normen for w in worte)


# --------------------------------------------------------------------------- write axis

def test_write_axis_stamps_the_corpus_item_type():
    """brenn_regionen stamps the corpus type onto what it burns: the fragment rule
    fires only beside a claimed EMAIL region, so a CORPUS_EXPECTED mailbox simulates
    a detector without the wave 9 rule and leaves the fragment readable (S18)."""
    from app_capture_ink_gate import brenn_regionen

    from src.pipeline.ocr_engine import OCRToken

    fragment = OCRToken(token_id=0, text="Toma=", x=76, y=255, w=40, h=10,
                        confidence=1.0, line_id=0, block_id=0)
    mailbox = OCRToken(token_id=1, text="tomasz.wisniewski@beispielhandel.example",
                       x=220, y=255, w=190, h=10, confidence=1.0, line_id=0, block_id=1)
    normen = {norm(fragment.text), norm(mailbox.text)}
    regionen = brenn_regionen([fragment, mailbox], normen, typen={norm(mailbox.text): "EMAIL"})
    stempel = {norm(r.text): r.data_type for r in regionen}
    assert stempel[norm(mailbox.text)] == "EMAIL"
    assert stempel[norm(fragment.text)] == "CORPUS_EXPECTED", "unstamped token keeps the default"


def _s18_write_axis(fragment_text: str, tmp_path: Path, engine, monkeypatch: pytest.MonkeyPatch,
                    indep=None) -> dict:
    """Run the real S18 gate with a hand-written source read: the damaged fragment
    and the mailbox of the same row, nothing else. The second read (written file)
    comes back empty, so leaks can only come from unclaimed surviving ink."""
    from src.pipeline.ocr_engine import OCRToken

    fragment = OCRToken(token_id=0, text=fragment_text, x=76, y=255, w=40, h=10,
                        confidence=1.0, line_id=0, block_id=0)
    mailbox = OCRToken(token_id=1, text="tomasz.wisniewski@beispielhandel.example",
                       x=220, y=255, w=190, h=10, confidence=1.0, line_id=0, block_id=1)
    tokens = [fragment, mailbox]
    aufrufe = {"n": 0}

    def _lesen(png, _engine):
        aufrufe["n"] += 1
        return tokens if aufrufe["n"] == 1 else []

    monkeypatch.setattr(sys.modules["app_capture_schreib_achse"], "lesen", _lesen)
    return pruefe_szene("S18_Cloud_Freigabe_Dialog.png", SZENEN["S18_Cloud_Freigabe_Dialog.png"],
                        MODELS, tmp_path, engine, mbert=_PassZweiLeer(), unabhaengig=indep)


def test_write_axis_claims_the_fragment_beside_a_claimed_mailbox(engine, tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    """The write axis simulates the product: beside the burned mailbox the damaged
    name fragment `Toma=` of the same row is claimed by the shipped fragment rule
    and burned too - the gate may not keep the wave 9 leak alive while the shipped
    detector no longer leaks it."""
    echt = _s18_write_axis("Toma=", tmp_path, engine, monkeypatch)
    assert echt["status"] == "PARTIAL", echt
    assert echt["regionen"] >= 2, echt
    assert "tomasz.wisniewski@beispielhandel.example" not in echt["ungedeckt"], echt
    assert echt["pixel_gate_fehler"] == [], echt
    assert echt["ram_genullt"] is True


def test_write_axis_leaves_a_non_prefix_damaged_word_alone(engine, tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    """A damaged word that is no prefix of the mailbox's person part makes no
    claim: the same scene burns exactly one region less than with `Toma=`."""
    echt = _s18_write_axis("Toma=", tmp_path, engine, monkeypatch)
    fremd = _s18_write_axis("Wiinie=", tmp_path, engine, monkeypatch)
    assert fremd["status"] == "PARTIAL", fremd
    assert fremd["regionen"] == echt["regionen"] - 1, (echt, fremd)


# --------------------------------------------------------------------------- detector axis

def _detektor_achse(name: str, tmp_path: Path, engine) -> dict:
    """Render a scene and run the real detector over it."""
    erw = Erwartungen()
    SZENEN[name](erw, tmp_path, name)
    return detektor_achse(
        erw.dateien[name], erw.bleibt_lesbar[name], tmp_path / name,
        engine, classifier_fuer(MODELS), tmp_path, name,
    )


def test_detector_axis_states_every_ground_truth_item(engine, tmp_path: Path):
    """Every expected item gets a state - none is silently dropped."""
    bericht = _detektor_achse("S16_IDE_Terminal_Build.png", tmp_path, engine)
    zustände = {b["zustand"] for b in bericht["befunde"]}
    assert len(bericht["befunde"]) == 3, bericht
    assert zustände <= {ENTFERNT, LECK, ZWEIFEL, UNLESBAR}, bericht
    assert bericht["ram_genullt"] is True


def test_detector_axis_removes_the_readable_pii(engine, tmp_path: Path):
    """The name and the mailbox of the terminal scene must be gone from the file."""
    bericht = _detektor_achse("S16_IDE_Terminal_Build.png", tmp_path, engine)
    entfernt = {b["text"] for b in bericht["befunde"] if b["zustand"] == ENTFERNT}
    assert "Maximilian von Bergmann" in entfernt, bericht
    assert "petra.nowak@beispielhandel.example" in entfernt, bericht
    # The rescued key: where the front-end demonstrably reads the word (Linux
    # ONNX), the structural prefix rule claims it and the whole word box is
    # burned. Where the render lets the front-end miss even the prefix
    # (windows-latest PIL render), the item makes no claim (UNLESBAR) - it is
    # never counted as clean and never a leak.
    schluessel = next(b for b in bericht["befunde"] if b["text"] == SCHLUESSEL[1])
    assert schluessel["zustand"] in (ENTFERNT, UNLESBAR), bericht
    assert not bericht["fehlalarme"], bericht


def test_detector_axis_keeps_the_label_of_a_login_secret(engine, tmp_path: Path):
    """S21: three secrets, each one sitting behind its label word.

    The split arbiter used to tear the "w" of "Passwort:" into "~v" (Windows,
    Segoe UI 18px); the label-value rule lost its label and two of the three
    secrets stayed readable in the written file. An item the front-end cannot
    read makes no claim - but no item may leak and nothing may be a false alarm.
    """
    bericht = _detektor_achse("S21_Zugangsdialog.png", tmp_path, engine)
    assert not any(b["zustand"] == LECK for b in bericht["befunde"]), bericht
    assert not bericht["fehlalarme"], bericht


def test_detector_axis_does_not_pass_vacuously(engine, tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    """A detector that claims nothing must fail the scene, not pass it."""
    class _Stumm:
        def classify(self, tokens, enable_ip_address: bool = False, zweit_lesung=None):
            return []

    monkeypatch.setattr(sys.modules[__name__], "classifier_fuer", lambda _modelle: _Stumm())
    bericht = _detektor_achse("S16_IDE_Terminal_Build.png", tmp_path, engine)
    assert bericht["status"] == "FAIL", bericht
    assert bericht["regionen"] == 0
    assert any(b["zustand"] == LECK for b in bericht["befunde"]), bericht


def test_detector_axis_reports_a_surviving_item_as_leak(engine, tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    """Without the burn the item survives - the axis has to call that a leak."""
    from src.pipeline.redactor import RedactionPipeline

    original = RedactionPipeline.commit_and_save_redacted_png

    def _ohne_brand(sec_buf, regions, output_path, padding: int = 4, promote_doubts: bool = False):
        # Write the untouched pixels instead of the burned ones.
        save = original.__func__ if hasattr(original, "__func__") else original
        return save(sec_buf, [], output_path, padding, promote_doubts)

    monkeypatch.setattr(
        "app_capture_detector_axis.RedactionPipeline.commit_and_save_redacted_png",
        staticmethod(_ohne_brand),
    )
    bericht = _detektor_achse("S16_IDE_Terminal_Build.png", tmp_path, engine)
    assert bericht["status"] == "FAIL", bericht
    assert any(b["zustand"] == LECK for b in bericht["befunde"]), bericht


def test_detector_axis_makes_no_leak_claim_without_a_readable_survivor(engine, tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    """Surviving ink that the front-end cannot read is not a leak claim.

    The detector's region covers the anchored key and the burn removes the
    readable ink; the ink gate is forced to still report surviving pixels.
    ENTFERNT is unreachable (ink survived), but the re-read carries no norm of
    the item - so the axis states no claim (UNLESBAR) and the scene stays
    UNVOLLSTAENDIG, never a fake PASS and never a fake leak.
    """
    import app_capture_detector_axis as achse

    monkeypatch.setattr(achse, "ueberlebende_ink", lambda *args, **kwargs: 5)
    bericht = _detektor_achse("S16_IDE_Terminal_Build.png", tmp_path, engine)
    schluessel = next(b for b in bericht["befunde"] if b["text"] == SCHLUESSEL[1])
    assert schluessel["zustand"] == UNLESBAR, bericht
    assert bericht["status"] == "UNVOLLSTAENDIG", bericht


# --------------------------------------------------------------------------- independent reader

class _IndepFake:
    """Duck-typed IndependentOcr stand-in: words() gets the pre-image first, then the written file."""

    verfuegbar = True

    def __init__(self, vor, nach):
        self._vor = vor
        self._nach = nach
        self._aufrufe = 0

    def words(self, _png):
        self._aufrufe += 1
        return self._vor if self._aufrufe == 1 else self._nach


def test_indep_unavailable_keeps_report_shape(engine, tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    """Without the independent reader the report carries the three indep keys in
    their unavailable form and the verdict comes from the existing axes alone."""
    bericht = _s18_write_axis("Toma=", tmp_path, engine, monkeypatch)
    assert bericht["indep_verfuegbar"] is False
    assert bericht["indep_leaks"] == []
    assert bericht["indep_funde"] == []
    assert bericht["status"] == "PARTIAL", bericht
    assert bericht["pixel_gate_fehler"] == []


def test_indep_reads_a_burned_form_post_burn_fails_the_scene(engine, tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    """The independent reader reads, from the file the app wrote, a form that was
    readable before the burn: `nach ∩ gelesen` is a leak by definition - burned
    pixels are destroyed, whatever front-end reads them afterwards."""
    email = "tomasz.wisniewski@beispielhandel.example"
    fake = _IndepFake(vor=[email], nach=[email])
    bericht = _s18_write_axis("Toma=", tmp_path, engine, monkeypatch, indep=fake)
    assert bericht["indep_verfuegbar"] is True
    assert bericht["indep_leaks"] == [norm(email)]
    assert bericht["status"] == "FAIL", bericht


def test_indep_funde_sind_belege_keine_verdicte(engine, tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    """An item the independent reader sees only post-burn was never readable pre-
    burn by it: that is evidence for the detector's recall gap, not a verdict
    against the write path - the scene must not FAIL for it."""
    email = "tomasz.wisniewski@beispielhandel.example"
    fake = _IndepFake(vor=[email], nach=["Wisniewski"])
    bericht = _s18_write_axis("Toma=", tmp_path, engine, monkeypatch, indep=fake)
    assert bericht["indep_leaks"] == []
    assert bericht["indep_funde"] == [norm("Wisniewski")]
    assert bericht["status"] == "PARTIAL", bericht


def test_indep_lesung_ohne_positive_kontrolle_bleibt_void(engine, tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    """Nothing expected readable pre-burn by the independent reader: its verdict is
    void - no leak claim, and no evidence claim either, from an unproven reading."""
    email = "tomasz.wisniewski@beispielhandel.example"
    fake = _IndepFake(vor=["fremde_zeichenkette"], nach=[email])
    bericht = _s18_write_axis("Toma=", tmp_path, engine, monkeypatch, indep=fake)
    assert bericht["indep_verfuegbar"] is True
    assert bericht["indep_leaks"] == []
    assert bericht["indep_funde"] == []
    assert bericht["status"] == "PARTIAL", bericht


def test_indep_reads_a_word_of_a_burned_merged_carrier_fails_the_scene(engine, tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    """The engine reads the two-word name as ONE merged carrier token and the write
    path burns the carrier box, so its words count as burned. When the independent
    reader still reads a single word of that item from the written file, that is a
    burn failure - the gate may not file it as evidence (`indep_funde`) just
    because carrier and word form differ."""
    from src.pipeline.ocr_engine import OCRToken

    merged = OCRToken(token_id=0, text="MaximilianvonBergmann", x=205, y=484, w=200, h=11,
                      confidence=1.0, line_id=0, block_id=0)
    aufrufe = {"n": 0}

    def _lesen(png, _engine):
        aufrufe["n"] += 1
        return [merged] if aufrufe["n"] == 1 else []

    monkeypatch.setattr(sys.modules["app_capture_schreib_achse"], "lesen", _lesen)
    fake = _IndepFake(vor=["Maximilian", "Bergmann"], nach=["Bergmann"])
    bericht = pruefe_szene("S16_IDE_Terminal_Build.png", SZENEN["S16_IDE_Terminal_Build.png"],
                           MODELS, tmp_path, engine, mbert=_PassZweiLeer(), unabhaengig=fake)
    assert bericht["indep_verfuegbar"] is True
    assert bericht["indep_leaks"] == [norm("Bergmann")], bericht
    assert bericht["status"] == "FAIL", bericht
