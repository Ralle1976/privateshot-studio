# PrivateShot Studio Wiki

Willkommen zur technischen und anwendungsorientierten Dokumentation von **PrivateShot Studio** (`v3.1.0` veröffentlicht; Entwicklungsstand `main` inklusive Waves 16–20, Opt-in-`IP_ADDRESS`-Schutzebene, Wave-22 Multi-Capture RAM Session-Tray & Studio-Erklärvideos) — einer offline-fähigen Windows-Anwendung (C++17 + ONNX Runtime `CPUExecutionProvider`) zur automatischen DSGVO-Schwärzung und Screenshot-Annotation direkt im Arbeitsspeicher.

> **Sprach-Hinweis:** Dieses Wiki erklärt Benutzeroberfläche, Werkzeuge, Einstellungen und Prüf-Gates auf Deutsch (mit englischen Entwickler-Kapiteln für Contributors und Security-Audits). Quellcode, Issues und Pull Requests im Repository sind auf Englisch.

---

## Navigation

| Bereich | Seite | Zielgruppe |
|---|---|---|
| **Praxis-Einstieg** | [Anleitung-Deutsch](Anleitung-Deutsch.md) | Installation, 4 Aufnahmewege, 30-Sekunden-Ablauf, Export-Gate, Datei-Wächter |
| **Oberfläche & Tools** | [Oberflaeche-und-Werkzeuge](Oberflaeche-und-Werkzeuge.md) | 4-Zonen-Studio-UI, 11 Werkzeuge, Farbenblindheit, Multi-Capture RAM-Ablage & Rapid-Review |
| **Einstellungen & Schutz** | [Einstellungen-und-Schutzebenen](Einstellungen-und-Schutzebenen.md) | 6+1 Schutzebenen & Server-/Log-Profil (`F4`), Hotkeys, `privateshot_ui.cfg`, Portable-Modus |
| **Erklärvideos** | [Erklaervideos-und-Handbuch](Erklaervideos-und-Handbuch.md) · [Video-Player öffnen](https://ralle1976.github.io/privateshot-studio/) | 6 Kapitel-Videos (MP4 H.264/AAC + WebM VP8/Opus `Orus`) im Browser abspielen |
| **Sicherheit & DSGVO** | [Security-and-GDPR-Verification](Security-and-GDPR-Verification.md) | Prüfbare Offline- & RAM-Only-Garantien, PE-IAT-Check, Export-Reread-Gate, Grenzen (T6) |
| **Wissens-Hub & LFM-3** | [Optional-LFM3-and-Knowledge-Hub](Optional-LFM3-and-Knowledge-Hub.md) | Zero-PII Knowledge Hub (`F8`), `v3 -> v4` (24D), optionaler lokaler Tiefenscan |
| **Architektur & Code** | [Architecture-and-Code-Map](Architecture-and-Code-Map.md) | Native C++17-Module nach dem App-Shell-Split (Wave 18), Invarianten, offene Umbauten |
| **Release & Gates** | [Release-und-Pruefgates](Release-und-Pruefgates.md) | `release_readiness.py`, `check_showcase_freshness.py`, ClearType-Korpus & Tag-Hinweise |

---

## Überprüfbare Kern-Eigenschaften

| Eigenschaft | Technische Umsetzung | Direkt prüfbarer Nachweis |
|---|---|---|
| **0 Netzwerk-DLLs** | `PrivateShot.exe` linkt weder `ws2_32.dll`, `wininet.dll`, `winhttp.dll`, `mswsock.dll` noch `dnsapi.dll` | `PrivateShot.exe --inspect-resources` & CI Windows Outbound Firewall Block |
| **RAM-only Verarbeitung** | Roh-BGRA-Puffer berühren kein `%TEMP%`; `RtlSecureZeroMemory` + `0x00`-Prüfung nach Export/Wipe & im Session-Tray (`<= 5 Slots / 256 MiB`) | `PrivateShot.exe --self-test out.png`, `--test-session-tray` |
| **Burn → Annotate → Crop** | Schwärzung brennt zuerst unumkehrbar in die Pixel; Vektorpfeile, Text und Zuschnitt folgen danach | `PrivateShot.exe --test-v3-annotations` (`70/70` Assertions) |
| **Einheitliches Export-Gate** | Alle 4 Exportwege (`F10`, `F11`, Speichern, Datei-Wächter) fragen bei offenen gelben `▲ REVIEW`-Boxen | `ResolveExportDoubts` + `PrivateShot.exe --test-export-policy` |
| **Zero-PII Lernen (`F8`)** | Layer A (DPAPI-geschlüsselte HMAC-Hashes) bleibt lokal; Layer B (24D-Gewichte + `\d`-Formregeln) ist portabel | `PrivateShot.exe --test-knowledge-pack` |
| **Kein externes LLM nötig** | Embedded Stack (`Windows.Media.Ocr` + DistilBERT INT8 + Layout-MLP + 24D System-1 + ONNX-Fallback) läuft eigenständig | `benchmarks/train_seed_knowledge.py` (`96.8 %` Cold-Start-Recall auf synthetischem Split) |
