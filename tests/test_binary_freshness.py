"""The freshness guard and the rule it enforces, proven by real pytest runs.

Wave-12 finding: the first guard injected `usefixtures` during collection, which
pytest ignores (Function.fixturenames is fixed at __init__) - it read correct and
did nothing. So the wiring is not read here, it is run: a throwaway repo with the
real conftest, the real rule and stub binaries goes through `python -m pytest`.
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import time
import xml.etree.ElementTree as ET
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[1]
if str(REPO / "benchmarks") not in sys.path:
    sys.path.insert(0, str(REPO / "benchmarks"))

import binary_freshness as frische

NATIVE = Path("src") / "native"
MODULE_TEXTS = {
    "test_lauf.py": 'BENCH = "build/bench/bench_eval.exe"\n\n\ndef test_laeuft():\n    assert BENCH\n',
    "test_helfer.py": "from tests.test_lauf import BENCH\n\n\ndef test_laeuft():\n    assert BENCH\n",
    "test_app.py": 'EXE = "build/PrivateShot.exe"\n\n\ndef test_laeuft():\n    assert EXE\n',
    "test_setup.py": 'EXE = "build/PrivateShot-Setup.exe"\n\n\ndef test_laeuft():\n    assert EXE\n',
    "test_unberoehrt.py": "def test_laeuft():\n    assert True\n",
}


def _alt(pfad: Path, alter: float) -> None:
    """Age a file by `alter` seconds."""
    zeit = time.time() - alter
    os.utime(pfad, (zeit, zeit))


def _gebaut(tmp_path: Path) -> Path:
    """A throwaway repo, built a moment ago: every input 300 s old, every build product 100 s."""
    wurzel = tmp_path / "repo"
    (wurzel / "benchmarks").mkdir(parents=True)
    (wurzel / "tests").mkdir()
    (wurzel / "models").mkdir()
    (wurzel / NATIVE).mkdir(parents=True)
    shutil.copy(REPO / "conftest.py", wurzel / "conftest.py")
    shutil.copy(REPO / "benchmarks" / "binary_freshness.py", wurzel / "benchmarks" / "binary_freshness.py")
    (wurzel / "tests" / "__init__.py").write_text("", encoding="utf-8")
    for name, text in MODULE_TEXTS.items():
        (wurzel / "tests" / name).write_text(text, encoding="utf-8")
    for name in ("privateshot_inference", "label_value"):
        for endung in (".cpp", ".h"):
            (wurzel / NATIVE / f"{name}{endung}").write_text("// stub\n", encoding="utf-8")
    for name in ("main_win32.cpp", "installer_main.cpp", "installer_resource.h", "resource.h"):
        (wurzel / NATIVE / name).write_text("// stub\n", encoding="utf-8")
    (wurzel / NATIVE / "installer.rc").write_text('IDR_APP RCDATA "..\\\\..\\\\build\\\\PrivateShot.exe"\n', encoding="utf-8")
    (wurzel / NATIVE / "resources.rc").write_text(
        '#include "resource.h"\nIDR_X RCDATA "..\\\\..\\\\models\\\\x.bin"\n', encoding="utf-8")
    (wurzel / "models" / "x.bin").write_bytes(b"m")
    (wurzel / "benchmarks" / "bench_eval.cpp").write_text("// stub\n", encoding="utf-8")
    produkte = [ziel for ziel, _ in frische.bench_plan(wurzel)]
    produkte += [wurzel / frische.BENCH_EXE, wurzel / frische.APP_EXE, wurzel / frische.SETUP_EXE]
    # One clock reading and a per-file offset: "now - 100" evaluated per file
    # produced identical mtimes where time.time() is coarse (Windows up to Python
    # 3.12: 15.6 ms ticks), and the rule counts equal mtimes as stale.
    jetzt = time.time()
    for pfad in wurzel.rglob("*"):
        if pfad.is_file():
            os.utime(pfad, (jetzt - 300, jetzt - 300))
    for index, pfad in enumerate(produkte):
        pfad.parent.mkdir(parents=True, exist_ok=True)
        # Ein echtes Build-Produkt hat Inhalt: ein zero-byte .obj wuerde als stale
        # gelten (LNK1136), ein zero-byte .exe/.res nicht. Frische Produkte brauchen
        # also non-zero Inhalt, damit der mtime-Vergleich allein entscheidet.
        pfad.write_bytes(b"\x00\x01\x02\x03")
        stamp = jetzt - 100 + index * 0.05
        os.utime(pfad, (stamp, stamp))
    return wurzel


def _pytest_lauf(wurzel: Path, tmp_path: Path) -> dict[tuple[str, str], tuple[str, str]]:
    """(module, test) -> (outcome, message) of a real pytest run inside the throwaway repo."""
    xml = tmp_path / "junit.xml"
    env = {k: v for k, v in os.environ.items() if k not in ("PYTEST_ADDOPTS", "PYTEST_PLUGINS")}
    env["PYTEST_DISABLE_PLUGIN_AUTOLOAD"] = "1"
    env["PYTHONIOENCODING"] = "utf-8"
    run = subprocess.run([sys.executable, "-m", "pytest", "tests", "-q", "-p", "no:cacheprovider", f"--junitxml={xml}"],
                         cwd=wurzel, env=env, capture_output=True, text=True, encoding="utf-8", errors="replace",
                         timeout=180)
    assert run.returncode in (0, 1), run.stdout + run.stderr
    laeufe = {}
    for fall in ET.parse(xml).iter("testcase"):
        # Only <error> used to be told apart: a failed or skipped test passed as "passed" here.
        zustand = next((k for k in ("error", "failure", "skipped") if fall.find(k) is not None), None)
        if zustand is None:
            laeufe[(fall.get("classname"), fall.get("name"))] = ("passed", "")
        else:
            laeufe[(fall.get("classname"), fall.get("name"))] = (zustand, fall.find(zustand).get("message") or "")
    return laeufe


def test_stale_binaries_error_with_their_remedy(tmp_path):
    """Each guarded module fails with the rebuild command of ITS binary; an unguarded module passes."""
    wurzel = _gebaut(tmp_path)
    _alt(wurzel / NATIVE / "label_value.h", 50)
    _alt(wurzel / frische.BENCH_EXE, 10)  # re-signed yesterday: a fresh timestamp over stale objects
    _alt(wurzel / NATIVE / "main_win32.cpp", 50)
    _alt(wurzel / NATIVE / "installer.rc", 50)

    laeufe = _pytest_lauf(wurzel, tmp_path)

    assert len(laeufe) == len(MODULE_TEXTS)
    for modul in ("test_lauf", "test_helfer"):
        status, meldung = laeufe[("tests." + modul, "test_laeuft")]
        assert status == "error", meldung
        assert "python benchmarks/build_bench.py" in meldung and "src/native/label_value.h" in meldung
    status, meldung = laeufe[("tests.test_app", "test_laeuft")]
    assert status == "error" and "PrivateShot.exe" in meldung and "python build_native.py" in meldung
    status, meldung = laeufe[("tests.test_setup", "test_laeuft")]
    assert status == "error" and "PrivateShot-Setup.exe" in meldung and "src/native/installer.rc" in meldung
    assert laeufe[("tests.test_unberoehrt", "test_laeuft")] == ("passed", "")


def test_fresh_binaries_change_nothing(tmp_path):
    wurzel = _gebaut(tmp_path)
    assert set(_pytest_lauf(wurzel, tmp_path).values()) == {("passed", "")}


def test_the_run_report_tells_a_failed_test_from_a_passed_one(tmp_path):
    """The helper's own honesty: a stub test that fails must not be recorded as passed."""
    wurzel = _gebaut(tmp_path)
    (wurzel / "tests" / "test_unberoehrt.py").write_text("def test_laeuft():\n    assert False\n", encoding="utf-8")
    assert _pytest_lauf(wurzel, tmp_path)[("tests.test_unberoehrt", "test_laeuft")][0] == "failure"


def test_missing_binaries_are_left_to_the_modules_own_skip(tmp_path):
    """Without a binary the guard is silent: the modules skip, nodes without a toolchain keep working."""
    wurzel = _gebaut(tmp_path)
    for exe in (frische.BENCH_EXE, frische.APP_EXE, frische.SETUP_EXE):
        (wurzel / exe).unlink()
    assert set(_pytest_lauf(wurzel, tmp_path).values()) == {("passed", "")}


def test_a_stale_root_copy_is_judged_when_the_build_copy_is_absent(tmp_path):
    """build_native.py copies the app to the repo root, and a module may fall back to that copy.

    A guard over build/ alone would be silent here and let yesterday's root copy run.
    """
    wurzel = _gebaut(tmp_path)
    kopie = wurzel / "PrivateShot.exe"
    shutil.copy(wurzel / frische.APP_EXE, kopie)
    _alt(kopie, 100)
    (wurzel / frische.APP_EXE).unlink()
    _alt(wurzel / NATIVE / "main_win32.cpp", 50)

    status, meldung = _pytest_lauf(wurzel, tmp_path)[("tests.test_app", "test_laeuft")]

    assert status == "error", meldung
    assert "python build_native.py" in meldung and "PrivateShot.exe" in meldung
    assert "PrivateShot.exe` entfernen" in meldung


def test_the_benchmark_is_judged_over_its_objects_not_its_timestamp(tmp_path):
    """build_native.py re-signs every bench_*.exe: a fresh timestamp must not hide a stale object."""
    wurzel = _gebaut(tmp_path)
    _alt(wurzel / NATIVE / "label_value.h", 50)
    _alt(wurzel / frische.BENCH_EXE, 10)
    funde = frische.stale_quellen(wurzel / frische.BENCH_EXE, wurzel)
    assert [pfad.name for pfad in funde] == ["label_value.h"]


def test_the_benchmark_is_stale_when_the_link_predates_an_object(tmp_path):
    wurzel = _gebaut(tmp_path)
    _alt(wurzel / "build" / "bench" / "psi.obj", 50)
    funde = frische.stale_quellen(wurzel / frische.BENCH_EXE, wurzel)
    assert "psi.obj" in [pfad.name for pfad in funde]


def test_a_missing_object_makes_the_benchmark_stale(tmp_path):
    wurzel = _gebaut(tmp_path)
    (wurzel / "build" / "bench" / "psi.obj").unlink()
    funde = frische.stale_quellen(wurzel / frische.BENCH_EXE, wurzel)
    assert wurzel / NATIVE / "privateshot_inference.cpp" in funde


def test_the_embedded_models_belong_to_the_resources(tmp_path):
    """A re-fetched model recompiles the .res - the builder used to see only the script."""
    wurzel = _gebaut(tmp_path)
    _alt(wurzel / "models" / "x.bin", 50)
    ziel, eingaenge = frische.bench_plan(wurzel)[-1]
    assert ziel.name == frische.RESOURCE[1] and wurzel / "models" / "x.bin" in eingaenge
    assert frische.neuere_quellen(ziel, eingaenge) == [wurzel / "models" / "x.bin"]


def test_the_installer_is_judged_over_the_app_and_its_own_files(tmp_path):
    wurzel = _gebaut(tmp_path)
    _alt(wurzel / frische.APP_EXE, 50)
    assert frische.stale_quellen(wurzel / frische.SETUP_EXE, wurzel) == [wurzel / frische.APP_EXE]
    assert frische.stale_quellen(wurzel / frische.APP_EXE, wurzel) == []


def test_a_foreign_binary_is_not_judged(tmp_path):
    """An A/B copy or a packaged build is the caller's deliberate choice."""
    wurzel = _gebaut(tmp_path)
    fremd = tmp_path / "alt" / "PrivateShot.exe"
    fremd.parent.mkdir()
    fremd.write_bytes(b"")
    _alt(fremd, 1000)
    assert frische.stale_meldung(fremd, wurzel) is None


def test_the_trees_own_name_is_found_whatever_case_it_is_spelled_in():
    """On Windows `--exe build\\privateshot.exe` is the shipped binary, not a foreign one."""
    assert frische.baum_name(Path("BUILD") / "privateshot.exe") == "PrivateShot.exe"
    assert frische.baum_name(Path("build") / "bench" / "Bench_Eval.EXE") == "bench_eval.exe"
    assert frische.baum_name(Path("build") / "other.exe") is None


@pytest.mark.skipif(os.name != "nt", reason="a differently cased path is the same file only on Windows")
def test_a_lower_cased_in_tree_binary_is_judged(tmp_path):
    wurzel = _gebaut(tmp_path)
    _alt(wurzel / NATIVE / "main_win32.cpp", 50)
    meldung = frische.stale_meldung(wurzel / "BUILD" / "privateshot.exe", wurzel)
    assert meldung is not None and "PrivateShot.exe" in meldung and "python build_native.py" in meldung


def test_the_message_names_relatives_and_the_remedy(tmp_path):
    wurzel = _gebaut(tmp_path)
    _alt(wurzel / NATIVE / "main_win32.cpp", 50)
    meldung = frische.stale_meldung(wurzel / frische.APP_EXE, wurzel)
    assert "src/native/main_win32.cpp" in meldung and "python build_native.py" in meldung
    assert str(wurzel) not in meldung


def test_the_real_resources_bring_their_embedded_models():
    """rc.exe resolves embedded paths against the script's directory, not the working directory."""
    eingaenge = frische.rc_eingaenge(REPO / NATIVE / "resources.rc")
    assert REPO / "models" / "model_manifest.json" in eingaenge
    assert REPO / "models" / "ner_mbert_p1.bin" in eingaenge
    if not (REPO / "models" / "ner_mbert_p1.bin").is_file():
        # Fetched, not tracked: a fresh clone carries the manifest, not the weights.
        pytest.skip("NER weights not fetched (`python scripts/fetch_models.py`)")
    assert all(q.is_file() for q in eingaenge), [str(q) for q in eingaenge if not q.is_file()]


def test_the_real_installer_inputs_cover_the_help_page_and_the_app():
    quellen = frische.setup_quellen(REPO)
    assert REPO / "build" / "PrivateShot.exe" in quellen
    assert REPO / "PrivateShot_Hilfe.html" in quellen
    assert REPO / NATIVE / "installer_main.cpp" in quellen
    assert REPO / NATIVE / "installer_main.cpp" not in frische.app_quellen(REPO)


def test_the_guard_never_builds():
    """Test runs stay deterministic: a stale binary is reported, never recompiled."""
    text = (REPO / "conftest.py").read_text(encoding="utf-8")
    assert "subprocess" not in text and "build_bench" not in text and "build_native" not in text
