"""The verdict of the Studio-export leak gate, pinned on a stub exporter.

The parts are pinned in `test_studio_export_leak_gate.py`; here they are wired,
over the stubs of `studio_export_stub.py` - no model, no native binary, no scene
that could decide the outcome. What the chain produces against the real binary is
pinned in `test_studio_export_echt.py`.
"""

from __future__ import annotations

import json
import sys
from pathlib import Path
from types import SimpleNamespace

import pytest

ROOT = Path(__file__).resolve().parents[1]
for _pfad in (ROOT, ROOT / "benchmarks"):
    if str(_pfad) not in sys.path:
        sys.path.insert(0, str(_pfad))

import studio_export_leak_gate as gate
from testkorpus.daten import BIRTE

from tests.studio_export_stub import JOBS, KAESTEN, SZENE, TINTE, Exporteur, Leser, szene

ECHTE = "S21_Zugangsdialog.png"
AUSSEN = "1 Pixel ausserhalb der Boxen veraendert"


@pytest.fixture
def kette(tmp_path, monkeypatch):
    """The gate over the stub scene. `messen` places the two readers and the exporter's faults."""
    monkeypatch.setattr(gate, "lesen", lambda png, engine: [])

    def messung(fehler=None, vorn=None, indep=None, ohne_indep=False):
        exporteur = Exporteur(fehler)
        zweiter = SimpleNamespace(verfuegbar=True, zeilen_mit_kasten=indep or Leser(luecke=False))
        monkeypatch.setattr(gate, "frontend_leser", lambda engine: vorn or Leser(luecke=True))
        monkeypatch.setattr(gate, "starte", exporteur)
        return gate.pruefe_szene(SZENE, szene, tmp_path, None, None if ohne_indep else zweiter), exporteur

    return messung


def test_vier_stile_gebrannt_sind_pass(kette, tmp_path):
    bericht, exporteur = kette()
    assert (bericht["status"], bericht["ohne_kasten"], bericht["daneben"]) == ("PASS", [], [])
    assert (bericht["indirekt_geortet"], bericht["ungelesen"]) == ([], [])
    assert bericht["indep_verfuegbar"] is True and bericht["negativ_pixel"] == []
    assert [e["job"] for e in bericht["exporte"]] == list(JOBS)
    for e in bericht["exporte"]:
        assert e["pixel"] == [], e["job"]
        assert all(b["ueberlebt"] == [] and b["verschmiert"] == [] and b["gestreckt"] == []
                   for b in e["leser"].values()), e["job"]
    # Two boxes from both readings; the detected job got no token and burns nothing.
    assert [e["boxen"] for e in bericht["exporte"]] == [2, 2, 2, 2, 0]
    # A flat box has no ink to read: the magnified reading runs over pixelate and blur alone.
    assert [e["leser"]["frontend"]["ausschnitte"] for e in bericht["exporte"]] == [0, 2, 2, 0, 0]
    # Only a blur reports what it left of the grey range; it never turns the verdict.
    assert [e["restamplitude"] for e in bericht["exporte"]] == [[], [], [42, 42], [], []]
    # The control: the export without a region is the source and reads like it.
    assert bericht["negativ"]["indep"]["ueberlebt"] == sorted(TINTE)
    assert exporteur.tsv.read_text(encoding="utf-8").splitlines()[:2] == [
        f"export\t{(tmp_path / SZENE).resolve()}\t{(tmp_path / 'manuell_blackout.png').resolve()}",
        f"export\t{(tmp_path / SZENE).resolve()}\t{(tmp_path / 'manuell_pixelate.png').resolve()}"]
    assert (tmp_path / "manuell_blackout.png.regions").read_text(encoding="ascii").splitlines() == [
        f"{x} {y} {w} {h} MANUAL_REDACTION BLACKOUT" for x, y, w, h in KAESTEN]


def test_ein_nicht_gebrannter_export_ist_fail(kette):
    bericht, _ = kette(dict.fromkeys(JOBS[:4], "unberuehrt"))
    assert bericht["status"] == "FAIL"
    exporte = bericht["exporte"]
    # Three styles are caught by their pixels as well; a blur box may hold anything.
    assert all(e["pixel"] for e in (exporte[0], exporte[1], exporte[3])) and exporte[2]["pixel"] == []
    assert all(e["leser"]["indep"]["ueberlebt"] == sorted(TINTE) for e in exporte[:4])


def test_ein_rest_den_nur_der_ausschnitt_liest(kette, tmp_path, capsys):
    """A blur that leaves one bar: too little ink for the whole file, a word in the crop."""
    bericht, _ = kette({"manuell_blur": "rest"})
    assert bericht["status"] == "FAIL"
    blur = bericht["exporte"][2]
    assert blur["pixel"] == []
    for name, b in blur["leser"].items():
        assert b["ueberlebt"] == [BIRTE.name], name
    assert Leser(luecke=True)(tmp_path / "manuell_blur.png") == []
    gate.drucke_szene(bericht)
    assert "LECK [indep] 'Birte Albrecht'" in capsys.readouterr().out


def test_ein_rest_den_nur_die_gestreckte_kopie_liest(kette, monkeypatch, capsys):
    """The plain crops read nothing of the blur; stretched over the full grey range the name
    is there - the view of a user who turns up the contrast of a zoomed box."""
    echt = gate.ausschnitt
    monkeypatch.setattr(gate, "ausschnitt", lambda png, kasten, leser, gestreckt=False:
                        [(kasten, BIRTE.name)] if gestreckt else echt(png, kasten, leser))
    bericht, _ = kette()
    assert bericht["status"] == "FAIL"
    for e in bericht["exporte"]:
        for name, b in e["leser"].items():
            # Only the blur spreads ink; a black, block or fill box is never read stretched.
            assert b["gestreckt"] == ([BIRTE.name] if e["job"] == "manuell_blur" else []), (e["job"], name)
            assert b["ueberlebt"] == [] and b["verschmiert"] == []
    gate.drucke_szene(bericht)
    out = capsys.readouterr().out
    assert "LECK [indep, gestreckt] 'Birte Albrecht'" in out and "LECK [frontend, gestreckt]" in out


def test_was_die_einfache_kopie_liest_steht_nicht_zweimal(kette, monkeypatch):
    monkeypatch.setattr(gate, "ausschnitt", lambda png, kasten, leser, gestreckt=False: [(kasten, BIRTE.name)])
    bericht, _ = kette()
    blur = bericht["exporte"][2]
    assert all(b["ueberlebt"] == [BIRTE.name] and b["gestreckt"] == [] for b in blur["leser"].values())


def test_pixel_ausserhalb_der_boxen_ist_fail(kette):
    bericht, _ = kette({**dict.fromkeys(JOBS, "aussen"), "negativ": "aussen"})
    assert bericht["status"] == "FAIL"
    assert bericht["negativ_pixel"] == [AUSSEN]
    assert all(e["pixel"] == [AUSSEN] for e in bericht["exporte"])


def test_mehr_gebrannt_als_berichtet_ist_fail(kette):
    """The export burned 4 px beyond every box it reports: the reading is clean, the pixels are not."""
    bericht, _ = kette(dict.fromkeys(JOBS[:4], "verschwiegen"))
    assert bericht["status"] == "FAIL"
    for e in bericht["exporte"][:4]:
        assert any(text.endswith(AUSSEN[2:]) for text in e["pixel"]), e["job"]
        assert all(b["ueberlebt"] == [] and b["verschmiert"] == [] for b in e["leser"].values()), e["job"]


def test_item_das_kein_leser_ortet_ist_unvollstaendig(kette, capsys):
    """No reading locates the mailbox, so nobody draws its box: unproven, never clean."""
    bericht, _ = kette(vorn=Leser(luecke=True, blind=[BIRTE.mail]), indep=Leser(luecke=False, blind=[BIRTE.mail]))
    assert (bericht["status"], bericht["ohne_kasten"], bericht["daneben"]) == ("UNVOLLSTAENDIG", [BIRTE.mail], [])
    assert [e["boxen"] for e in bericht["exporte"]] == [1, 1, 1, 1, 0]
    gate.drucke_szene(bericht)
    assert f"(kein Kasten, nicht gebrannt: {[BIRTE.mail]})" in capsys.readouterr().out


def test_item_das_nur_die_mailadresse_traegt_ist_unvollstaendig(kette, capsys):
    """Neither reader reads the name; the mailbox carries its surname and draws the box.
    The name's own line is not burned, and nothing says where it lies."""
    bericht, _ = kette(vorn=Leser(luecke=True, blind=[BIRTE.name]), indep=Leser(luecke=False, blind=[BIRTE.name]))
    assert (bericht["status"], bericht["ohne_kasten"], bericht["ungelesen"]) == ("UNVOLLSTAENDIG", [], [])
    assert (bericht["indirekt_geortet"], bericht["daneben"]) == ([BIRTE.name], [])
    assert [e["boxen"] for e in bericht["exporte"]] == [1, 1, 1, 1, 0]
    gate.drucke_szene(bericht)
    assert f"(nur ueber eine andere Zeile geortet, keine Lesung der eigenen: {[BIRTE.name]})" in capsys.readouterr().out


def test_eine_item_zeile_daneben_ist_unvollstaendig(kette, capsys):
    """Both readers misread the name and the mailbox carries its surname: the item counts as
    boxed, and its own line would stand readable beside every box under a PASS."""
    falsch = {BIRTE.name: "Birta Albrechl"}
    bericht, _ = kette(vorn=Leser(luecke=True, falsch=falsch), indep=Leser(luecke=False, falsch=falsch))
    assert (bericht["status"], bericht["ohne_kasten"], bericht["ungelesen"]) == ("UNVOLLSTAENDIG", [], [])
    assert bericht["indirekt_geortet"] == [BIRTE.name]
    assert [e["boxen"] for e in bericht["exporte"]] == [1, 1, 1, 1, 0]
    assert bericht["daneben"] == [("frontend", BIRTE.name, "Albrechl"), ("frontend", BIRTE.name, "Birta"),
                                  ("indep", BIRTE.name, "Birta Albrechl")]
    assert all(e["pixel"] == [] for e in bericht["exporte"])
    gate.drucke_szene(bericht)
    out = capsys.readouterr().out
    assert "(ausserhalb jedes Kastens zu lesen [indep] 'Birta Albrechl'" in out
    assert "kein Leck in einer Box" in out


def test_item_das_der_zweite_nie_las_ist_unvollstaendig(kette):
    bericht, _ = kette(indep=Leser(luecke=False, blind=[BIRTE.mail]))
    assert (bericht["status"], bericht["ungelesen"], bericht["ohne_kasten"]) == ("UNVOLLSTAENDIG", [BIRTE.mail], [])


def test_ohne_zweiten_leser_ist_unvollstaendig(kette):
    bericht, _ = kette(ohne_indep=True)
    assert (bericht["status"], bericht["indep_verfuegbar"]) == ("UNVOLLSTAENDIG", False)
    assert all(set(e["leser"]) == {"frontend"} for e in bericht["exporte"])


def test_was_kein_leser_liest_ist_void(kette):
    bericht, _ = kette(vorn=Leser(luecke=True, blind=TINTE), indep=Leser(luecke=False, blind=TINTE))
    assert bericht["status"] == "VOID"
    assert bericht["ohne_kasten"] == sorted(TINTE)


def test_kontrolle_ohne_lesung_ist_messfehler(kette, capsys):
    """The unburned export is the source, and a reader that read the source reads nothing
    of it: the chain measures nothing, and leaves with 2 instead of a verdict."""
    stumm = ["negativ.png"]
    with pytest.raises(SystemExit) as fehler:
        kette(vorn=Leser(luecke=True, stumm=stumm), indep=Leser(luecke=False, stumm=stumm))
    out = capsys.readouterr().out
    assert fehler.value.code == 2
    assert "[MESSFEHLER]" in out and "misst nichts" in out


def test_job_ohne_ausgabe_ist_messfehler(kette, capsys):
    with pytest.raises(SystemExit) as fehler:
        kette({"manuell_blur": "keine_ausgabe"})
    assert fehler.value.code == 2
    assert "[MESSFEHLER] Studio-Export manuell_blur.png: keine PNG und JSON geschrieben" in capsys.readouterr().out


@pytest.fixture
def json_datei(monkeypatch, tmp_path):
    """main() with the binary, the models and the scene stubbed; returns the file of the reports."""
    monkeypatch.setattr(gate, "verlange_frisch", lambda exe: exe)
    monkeypatch.setattr(gate, "Stage1LayoutOCREngine", lambda *a, **k: object())
    monkeypatch.setattr(gate, "IndependentOcr", lambda: SimpleNamespace(verfuegbar=True))
    monkeypatch.setattr(gate, "require_indep_ocr", lambda: False)
    monkeypatch.setattr(sys, "argv", ["studio_export_leak_gate.py", "--ausgabe", str(tmp_path),
                                      "--json", str(tmp_path / "bericht.json"), "--szenen", ECHTE])
    return tmp_path / "bericht.json"


def _meldung(status: str) -> dict:
    """A scene report carrying every key the headline reads, over no export at all."""
    return {"szene": ECHTE, "status": status, "items": 0, "ohne_kasten": [], "daneben": [], "indirekt_geortet": [],
            "exporte": [], "negativ": {}, "negativ_pixel": [], "ungelesen": [], "indep_verfuegbar": True,
            "dauer_s": 0.0}


def test_fail_verlaesst_den_exit_code(json_datei, monkeypatch, capsys):
    monkeypatch.setattr(gate, "pruefe_szene", lambda *a, **k: _meldung("FAIL"))
    assert gate.main() == 1
    assert "[FAIL] 1 Szene(n)" in capsys.readouterr().out


def test_unvollstaendig_und_pass_bleiben_bei_null(json_datei, monkeypatch, capsys):
    monkeypatch.setattr(gate, "pruefe_szene", lambda *a, **k: _meldung("UNVOLLSTAENDIG"))
    assert gate.main() == 0
    assert "[UNVOLLSTAENDIG] 1 Szene(n)" in capsys.readouterr().out
    monkeypatch.setattr(gate, "pruefe_szene", lambda *a, **k: _meldung("PASS"))
    assert gate.main() == 0
    assert "[PASS]" in capsys.readouterr().out
    assert json.loads(json_datei.read_text(encoding="utf-8"))[0]["status"] == "PASS"


def test_void_ist_kein_pass(json_datei, monkeypatch, capsys):
    """A scene no reader read in the control is not proven: the run says so and leaves with 2,
    instead of printing PASS over a scene it never measured."""
    monkeypatch.setattr(gate, "pruefe_szene", lambda *a, **k: _meldung("VOID"))
    assert gate.main() == 2
    out = capsys.readouterr().out
    assert "[VOID] 1 Szene(n)" in out and "[PASS]" not in out


def test_unbekannte_szene_ist_messfehler(json_datei, monkeypatch):
    argv = ["studio_export_leak_gate.py", "--ausgabe", str(json_datei.parent), "--json", str(json_datei),
            "--szenen", "gibt-es-nicht.png"]
    monkeypatch.setattr(sys, "argv", argv)
    assert gate.main() == 2


def test_fehlendes_binary_endet_vor_dem_modell(monkeypatch, capsys):
    """An absent binary ends the gate with 2 before a model loads or a scene renders."""
    echte = Path.is_file
    monkeypatch.chdir(ROOT)
    monkeypatch.setattr(Path, "is_file", lambda self: False if self.name == gate.BENCH_EXE.name else echte(self))
    monkeypatch.setattr(gate, "Stage1LayoutOCREngine",
                        lambda *a, **k: pytest.fail("the gate loaded a model over an absent binary"))
    monkeypatch.setattr(sys, "argv", ["studio_export_leak_gate.py"])
    with pytest.raises(SystemExit) as fehler:
        gate.main()
    assert fehler.value.code == 2
    assert "fehlt" in capsys.readouterr().out
