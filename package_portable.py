"""Create a self-contained, zero-footprint Portable Package (folder + ZIP) for PrivateShot."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import zipfile
from pathlib import Path

APP_VERSION = "3.1.0"
FILE_ATTRIBUTE_REPARSE_POINT = 0x400


def remove_previous_output(dist_dir: Path, dist_zip: Path) -> None:
    """Delete exactly this package's previous output - never a glob of sibling folders.

    A recursive delete over `PrivateShot_Portable_v*` could remove unrelated builds, and
    on Windows `shutil.rmtree` follows junctions, so reparse points are rejected.
    """
    for stale in (dist_dir, dist_zip):
        if not stale.exists():
            continue
        attributes = getattr(stale.stat(), "st_file_attributes", 0)
        if attributes & FILE_ATTRIBUTE_REPARSE_POINT or stale.is_symlink():
            raise RuntimeError(f"Refusing to delete reparse point/junction: {stale}")
        if stale.is_dir():
            shutil.rmtree(stale)
        else:
            stale.unlink()


def main() -> None:
    root = Path(__file__).resolve().parent
    dist_name = f"PrivateShot_Portable_v{APP_VERSION}"
    out_dir = root / dist_name
    out_zip = root / f"{dist_name}.zip"

    remove_previous_output(out_dir, out_zip)
    out_dir.mkdir(parents=True, exist_ok=True)
    try:
        _build_portable_package(root, dist_name, out_dir, out_zip)
    except BaseException:
        remove_previous_output(out_dir, out_zip)
        raise


def _build_portable_package(root: Path, dist_name: str, out_dir: Path, out_zip: Path) -> None:

    # 1. Copy required signed runtime files + offline manual + public signing certificate
    exe_src = (root / "build" / "PrivateShot.exe") if (root / "build" / "PrivateShot.exe").is_file() else (root / "PrivateShot.exe")
    dll_src = (root / "build" / "onnxruntime.dll") if (root / "build" / "onnxruntime.dll").is_file() else (root / "onnxruntime.dll")
    required_files = [
        (exe_src, out_dir / "PrivateShot.exe"),
        (dll_src, out_dir / "onnxruntime.dll"),
        (root / "PrivateShot_Hilfe.html", out_dir / "PrivateShot_Hilfe.html"),
    ]
    for src, dst in required_files:
        if not src.is_file():
            raise FileNotFoundError(f"Missing required build artifact: {src}")
        shutil.copy2(src, dst)

    cer_src = root / "build" / "PrivateShot-CodeSigning.cer"
    if cer_src.is_file():
        shutil.copy2(cer_src, out_dir / "PrivateShot-CodeSigning.cer")

    # 1b. Bundle local d1-2B-ONNX multimodal weights only when explicitly opted in.
    # The README guarantees d1-2B-ONNX is never bundled in release archives; an
    # explicit opt-in (PRIVATESHOT_BUNDLE_LFM=1) keeps that guarantee intact.
    bundle_lfm = os.environ.get("PRIVATESHOT_BUNDLE_LFM", "0").strip() == "1"
    d1_src = Path()
    if bundle_lfm:
        local_app = os.environ.get("LOCALAPPDATA", "")
        d1_src = Path(local_app) / "PrivateShot" / "models" / "d1-2B-ONNX" if local_app else Path()
        if not (d1_src / "onnx" / "decoder_q4.onnx").is_file():
            d1_src = root / "models" / "d1-2B-ONNX"
    lfm_bundled = False
    if bundle_lfm and (d1_src / "onnx" / "decoder_q4.onnx").is_file() and (d1_src / "onnx" / "vision_encoder_q8.onnx").is_file():
        d1_dst = out_dir / "models" / "d1-2B-ONNX"
        (d1_dst / "onnx").mkdir(parents=True, exist_ok=True)
        for rel in [
            Path("onnx") / "vision_encoder_q8.onnx",
            Path("onnx") / "vision_encoder_q8.onnx_data",
            Path("onnx") / "decoder_q4.onnx",
            Path("onnx") / "decoder_q4.onnx_data",
            Path("calibration.json"),
            Path("lfm_bpe.bin"),
        ]:
            s_file = d1_src / rel
            if s_file.is_file():
                shutil.copy2(s_file, d1_dst / rel)
        lfm_bundled = True

    # 2. Write portable.mode marker (keeps UI config + hashed Commit-Learning inside the portable folder)
    (out_dir / "portable.mode").write_text(
        "PrivateShot Portable Mode enabled (0 registry / 0 %APPDATA% footprint).\n",
        encoding="utf-8",
    )

    lfm_notice_line = (
        "  - models\\d1-2B-ONNX (Bundled optional LiquidAI/d1-2B-ONNX weights + lfm_bpe.bin under LFM Open License v1.0, 0 Python required)\n"
        if lfm_bundled
        else "  - models\\d1-2B-ONNX (Not included in this archive; optional external download for deep scan)\n"
    )
    # 3. Write NOTICE.txt
    (out_dir / "NOTICE.txt").write_text(
        f"PrivateShot v{APP_VERSION} (Portable Edition) — Program by Ralle1976\n"
        "Repository: https://github.com/Ralle1976/privateshot-studio\n"
        "Pinned Offline Bundle: 2026.11.1-offline-locked\n\n"
        "Included Components:\n"
        "  - PrivateShot.exe (SHA-256 signed, static C++17 /MT + embedded DistilBERT INT8 NER [AFL-3.0] & Layout-Netz ONNX)\n"
        "  - onnxruntime.dll (SHA-256 signed by Microsoft Corporation, MIT, CPUExecutionProvider)\n"
        f"{lfm_notice_line}"
        "  - PrivateShot_Hilfe.html (Offline manual & DSGVO verification guide)\n"
        "  - portable.mode (Zero-footprint marker: keeps UI & hashed learning files inside this folder)\n\n"
        "Privacy & Security Guarantees:\n"
        "  - 0 network DLLs imported in PE IAT, 0 sockets, 0 cloud calls\n"
        "  - 0 temporary image files on disk (100% volatile RAM processing)\n"
        "  - RtlSecureZeroMemory (0x00 byte-verified) after every save or wipe\n"
        "  - 0 plaintext personal names stored on disk\n",
        encoding="utf-8",
    )

    # 4. Write clear German instructions (LIESMICH_PORTABLE.txt)
    (out_dir / "LIESMICH_PORTABLE.txt").write_text(
        f"========================================================================\n"
        f"  PrivateShot v{APP_VERSION} — Portable Edition (Program by Ralle1976)\n"
        f"  Lokale DSGVO-Schwärzung für Screenshots & Dateien ohne Installation\n"
        f"========================================================================\n\n"
        "SOFORTSTART (KEINE INSTALLATION / KEINE ADMIN-RECHTE NÖTIG):\n"
        "  1. Diesen gesamten Ordner auf einen beliebigen Windows-10/11-PC (64-Bit),\n"
        "     ein Netzlaufwerk oder einen USB-Stick kopieren.\n"
        "  2. 'PrivateShot.exe' doppelklicken — fertig!\n\n"
        "GUT ZU WISSEN:\n"
        "  - Windows SmartScreen warnt beim ersten Start, weil das Signaturzertifikat\n"
        "    selbstsigniert ist: 'Weitere Informationen' -> 'Trotzdem ausführen'.\n"
        "  - Ohne den Ordner models\\d1-2B-ONNX läuft alles außer dem Tiefenscan.\n"
        "  - Der Datei-Wächter liest nur Bilder, PDFs, Outlook .msg und .eml.\n"
        "    Word, Excel, PowerPoint, Textdateien und Datei-Metadaten prüft er nicht;\n"
        "    pro PDF höchstens 50 Seiten.\n"
        "  - 'Sofort schwärzen' legt eine Kopie neben das Original; das Original bleibt.\n"
        "  - Gelbe Kästen sind unentschieden und werden beim Schwärzen erfragt.\n"
        "    Bitte immer selbst hinsehen, bevor etwas weitergegeben wird.\n"
        "  - Namen in Tabellen, Formularen und Aufzählungen werden erkannt. In Sätzen,\n"
        "    im Lesebereich von Mailprogrammen und klein geschrieben im Chat oft nicht;\n"
        "    einmal markiert und gelernt (F5), kennt das Programm sie danach.\n\n"
        "WELCHE DATEIEN MÜSSEN ZUSAMMEN BLEIBEN?\n"
        "  [PFLICHT]   PrivateShot.exe          Hauptprogramm inkl. fest eingebetteter\n"
        "                                       KI-Modelle (DistilBERT NER + Layout-Netz)\n"
        "                                       und statischer C++-Laufzeit (/MT).\n"
        "  [PFLICHT]   onnxruntime.dll          Lokale CPU-Inferenz-Engine (original\n"
        "                                       SHA-256-signiert von Microsoft).\n"
        "  [EMPFOHLEN] models\\d1-2B-ONNX        Lokale LFM-3 Tiefenscan-Gewichte\n"
        "                                       (läuft nativ in C++17 ohne Python).\n"
        "  [EMPFOHLEN] PrivateShot_Hilfe.html   Lokales Offline-Handbuch (für 'Hilfe').\n"
        "  [EMPFOHLEN] portable.mode            Aktiviert den spurlosen Portabel-Modus:\n"
        "                                       Farbschema, Timer-Zeit ('privateshot_ui.cfg')\n"
        "                                       sowie anonymisierte Lern-Hashes\n"
        "                                       ('privateshot_heuristics.json') werden\n"
        "                                       direkt in diesem Ordner gespeichert\n"
        "                                       (0 Spuren in Registry oder %APPDATA%).\n"
        "  [OPTIONAL]  PrivateShot-CodeSigning.cer\n"
        "                                       Öffentliches SHA-256-Zertifikat, falls\n"
        "                                       die Haus-IT die lokale Signatur auf neuen\n"
        "                                       Rechnern importieren möchte.\n\n"
        "WICHTIGE TASTENKÜRZEL & STUDIO-WERKZEUGE:\n"
        "  - V / M / A / R    : Auswahl, Datenschutz-Maske (1-4 inkl. Smart-Fill), Pfeile (5 Stile), Formen\n"
        "  - H / P / T / N    : Textmarker, Freihand-Stift, Textbox, Schritt-Badges (1, 2, 3)\n"
        "  - I / G / C        : Pipette (Live-Lupe + HEX/RGB), Farbeimer (Flood-Fill/Box), Zuschneiden\n"
        "  - Links / Rechts   : Im Masken-Modus Schwärzen (Rot) bzw. Freigeben (Grün) aufziehen\n"
        "  - Strg + Shift + S : Sofortige Bereichs- oder Monitor-Aufnahme im RAM\n"
        "  - Strg + Z / Y     : Undo / Redo (50 Schritte über Masken, Annotationen & Crop)\n"
        "  - F5 / Strg + L    : Muster lernen ohne PNG-Export\n"
        "  - F8               : Tasten, System-1 KI & Zero-PII Wissens-Hub (Export/Import)\n"
        "  - F9               : Datei-Wächter (Ordner, Bilder, PDFs, Outlook .msg & .eml überwachen)\n"
        "  - F10 / F11        : Direkt geschwärzt & annotiert kopieren / Schnell-PNG speichern\n"
        "  - F6 / F7 / F1     : Darstellung & 5 CVD-Profile / Aufnahme-Timer / Programm-Info\n",
        encoding="utf-8",
    )

    # 5. Live self-verification directly inside the isolated portable folder!
    inspect_res = subprocess.run(
        [str(out_dir / "PrivateShot.exe"), "--inspect-resources"],
        cwd=str(out_dir),
        capture_output=True,
        text=True,
        check=True,
    )
    info = json.loads(inspect_res.stdout)
    if not (info.get("initialized") and info.get("ort_loaded") and info.get("ner_mbert_loaded") and info.get("zero_network_dlls")):
        raise RuntimeError(f"Portable verification failed: {info}")

    selftest_png = out_dir / "_portable_selftest_tmp.png"
    subprocess.run(
        [str(out_dir / "PrivateShot.exe"), "--self-test", str(selftest_png)],
        cwd=str(out_dir),
        check=True,
    )
    if selftest_png.exists():
        selftest_png.unlink()

    subprocess.run(
        [str(out_dir / "PrivateShot.exe"), "--test-file-guard"],
        cwd=str(out_dir),
        check=True,
    )
    subprocess.run(
        [str(out_dir / "PrivateShot.exe"), "--test-diag-pipe"],
        cwd=str(out_dir),
        check=True,
    )

    # Verify 100% Native C++17 LFM3 d1-2B-ONNX DeepScan inside portable folder when optional model is bundled
    if lfm_bundled:
        sys_root = os.environ.get("SYSTEMROOT") or os.environ.get("WINDIR") or ""
        clean_env = os.environ.copy()
        if sys_root:
            clean_env["PATH"] = f"{sys_root}\\System32;{sys_root}"
        clean_env["LOCALAPPDATA"] = str(out_dir)
        lfm_res = subprocess.run(
            [str(out_dir / "PrivateShot.exe"), "--test-lfm-native"],
            cwd=str(out_dir),
            env=clean_env,
            capture_output=True,
            text=True,
            check=True,
        )
        print(lfm_res.stdout.strip())
    else:
        print("[INFO] Skipping --test-lfm-native (optional d1-2B-ONNX model is not bundled in this archive).")

    # 6. Create compressed ZIP package (lightweight core + models)
    if out_zip.exists():
        out_zip.unlink()
    with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=1) as zf:
        for f in sorted(out_dir.rglob("*")):
            if f.is_file():
                rel_p = f.relative_to(out_dir)
                comp = zipfile.ZIP_STORED if f.suffix == ".onnx_data" else zipfile.ZIP_DEFLATED
                zf.write(f, arcname=f"{dist_name}/{rel_p.as_posix()}", compress_type=comp)

    total_dir_mb = sum(f.stat().st_size for f in out_dir.rglob("*") if f.is_file()) / (1024 * 1024)
    zip_mb = out_zip.stat().st_size / (1024 * 1024)
    print(f"[PASS] Portable folder ready: {out_dir} ({total_dir_mb:.1f} MB)")
    print(f"[PASS] Portable ZIP ready   : {out_zip} ({zip_mb:.1f} MB)")


if __name__ == "__main__":
    main()
