# Optional LFM-3 DeepScan & Zero-PII Knowledge Hub

## 1. Brauche ich ein externes LLM?

**Nein.** PrivateShot Studio arbeitet ab Werk **100 % eigenständig ohne externes LLM** über:
1. `Windows.Media.Ocr` (OS-integriert, offline) + ONNX-Fallback mit zweiter Segment-Lesung (`segment_reread`)
2. Eingebettetes `Multilingual DistilBERT NER INT8` (AFL-3.0, direkt aus `.rsrc` in den Arbeitsspeicher geladen)
3. Eingebettetes 40-Feature-Layout-MLP (`gliner25_pii_layout.onnx`) + deterministische Strukturregeln (IBAN, E-Mail, Telefon, Secrets, Dateinamen-Anker, opt-in IP-Layer)
4. Lokaler 24D-Bounded-EMA-RMSProp System-1-Adapter

Auf dem synthetischen Heldout-Benchmark (`BENCHMARK_REPORT.md`) erreicht dieser Core-Stack **`96.8 %` Cold-Start-Recall** bei **`100 %` Precision** (`~259 ms` mittlere Latenz) ohne externe Modelldateien.

---

## 2. Optionaler multimodaler Tiefenscan (`LiquidAI/d1-2B-ONNX`)

Wer Screenshots mit schwierigem Fließtext oder langen E-Mail-Körpern zusätzlich durch ein schwereres lokales multimodales Modell prüfen möchte, kann optional `LiquidAI/d1-2B-ONNX` (~1,95 GB) nachladen:

- **Offizielle Quelle:** [`https://huggingface.co/LiquidAI/d1-2B-ONNX`](https://huggingface.co/LiquidAI/d1-2B-ONNX)
- **Lizenz:** **LFM Open License v1.0** (kostenfreie kommerzielle Nutzung bis 10 Mio. USD Jahresumsatz; wegen dieser Umsatzschwelle ist das Modell bewusst **nicht** im MIT-Repository oder den Release-Archiven enthalten).
- **Trennung vom Binary:** Da `PrivateShot.exe` `0` Netzwerk-DLLs erzwingt, lädt ein separates, SHA-256-verifiziertes PowerShell-Skript das Modell lokal herunter:

```powershell
# Interaktive Lizenzbestätigung + SHA-256-Prüfung + lokaler Build von lfm_bpe.bin
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\fetch_optional_lfm3.ps1

# Bestehende Dateien offline verifizieren (0 Netzwerkaufrufe)
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\fetch_optional_lfm3.ps1 -VerifyOnly
```

Bei portabler Nutzung über `-TargetDir "<Portable-Ordner>\models\d1-2B-ONNX"` ablegen. Im Editor läuft der Tiefenscan asynchron im Arbeitsthread — die Oberfläche bleibt dabei bedienbar. Den Text über dem Bild lässt er stehen; ein von Hand gestarteter Lauf, der verworfen wird, weil das Bild inzwischen ersetzt, neu aufgenommen oder gespeichert wurde, meldet sich kurz als Hinweis.

---

## 3. Zero-PII Wissens-Hub (`F8`) & Migration (`v3 16D -> v4 24D`)

PrivateShot trennt lokales Lernen strikt in zwei Schichten:

- **Schicht A (gerätegebunden, wird nie exportiert):** Geschlüsselte 64-Bit-`HMAC-SHA-256`-Fingerabdrücke über Windows DPAPI (`privateshot_heuristics.json`) — keine Klartext-Namen.
- **Schicht B (portabel, streng Zero-PII):** 24D numerische Residual-Logit-Gewichte (`s1_delta_w`), EMA-RMSProp-Akkumulatoren (`s1_grad_sq`), kalibrierte Schwellenwerte und anonymisierte `#shape:`-/`\d`-Strukturregeln.

### Automatisches Upgrade älterer Profile (`schema_version 3 / 16D`)
Beim Update auf `schema_version 4` (`24D`):
- Alle Schicht-A-DPAPI-Hashes und eigene Regexes bleiben erhalten.
- Dimensionen `0..15` verschmelzen gelernte Gewichte mit dem eingebetteten Seed (`alpha = n / (n + 4 * c_seed)`).
- Dimensionen `16..23` initialisieren sauber aus dem eingebetteten Seed (`IDR_SEED_KNOWLEDGE`).

### Team-Abgleich & CLI-Harmonisierung
- **In der GUI (`F8` → *Tasten & KI*):** **Export (Zero-PII)** speichert ein reines `.json`-Paket; **Import & Merge** mischt ein Team-Paket sicher in die lokale Instanz (harte Prüfung gegen geleakte Hashes, `@`-Adressen oder überzogene Gewichte `L2 > 3.2`).
- **In CI-/Admin-Pipelines:** Mehrere `v3`- oder `v4`-Pakete deterministisch zusammenführen:
  ```powershell
  python scripts/harmonize_seed_knowledge.py `
    --base models/privateshot_seed_knowledge.json `
    --pack .\team_a_pack.json `
    --pack .\team_b_pack.json `
    --out .\harmonized_seed.json
  ```
