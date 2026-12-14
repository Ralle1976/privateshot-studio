# Launch texts — Show HN, Reddit, awesome-list PRs (v3.1.0)

Status: **prepared, not submitted** (`waiting_go`). Every claim below is
traceable to the repository — see the facts appendix at the bottom. If a claim
is not in the appendix, it must not appear in a post.

Repo: `https://github.com/Ralle1976/privateshot-studio`
Visuals for embedding: `docs/launch/social_preview_1280x640.png`,
`docs/launch/redaction_demo_before_after.png` (rendered by the test suite's
real write path, see `scripts/render_launch_visuals.py`).

---

## 1. Show HN

**Title** (single line, no hyperbole):

```
Show HN: PrivateShot Studio – offline PII redaction for Windows screenshots (MIT)
```

**Author's first comment** (posts the submission as a text comment):

```
Hi HN, I built PrivateShot Studio, a Windows tool that redacts personal data
out of screenshots before those screenshots can leak.

The problem it addresses: screenshots of tickets, banking portals, IDEs or
messengers go straight into bug trackers, chats and cloud tools — with API
keys, customer names or IBANs baked into the pixels.

How it works, in the order the code enforces it:

1. Capture to RAM. Buffers are wiped with RtlSecureZeroMemory and the wipe is
   verified (memory is checked to be 0x00 afterwards).
2. Detection, fully offline: Windows.Media.Ocr feeding an embedded DistilBERT
   NER (INT8, ~compact footprint) plus a 40-feature layout MLP and a 24D
   "System-1" stage. No external LLM, no API calls. Seven protection layers:
   person names, phone/fax, e-mail, finance (IBAN, tax IDs, API secrets),
   address/birth date, learned patterns — plus an opt-in IP layer for
   IPv4/IPv6 literals (off by default; IPv4/6 literals are online identifiers
   under GDPR Art. 4(1)).
3. Burn into the pixels before anything else happens. The export policy gate
   enforces "burn → annotate → crop" on all four export paths, so no code path
   can copy or crop the unredacted image first.

The offline claim is verifiable, not prose: the binary imports no network
stack at all — ws2_32, wininet, winhttp and mswsock are absent from the PE
import table, and CI checks this (it runs with a firewall rule and fails if
the binary tries to reach out). Zero PII leaves the machine because there is
no code that could send it.

Honest scope, and I want to be blunt about this:

- The published accuracy figures (96.8 % cold-start recall, 100 % precision,
  0 false positives) come from a held-out *synthetic* split of a rendered
  test corpus — not from real-world user screenshots.
- Printed text only: faces, handwriting, signatures, stamps are not detected
  automatically (manual mask tool exists).
- Names in free-form prose are the main recall gap; once marked and learned
  via F5, subsequent matches get detected.
- File Guard scans images, PDFs (max 50 pages), .msg and .eml — not Office
  files, archives or EXIF/PDF metadata.

C++17, MIT. Ships as a user-space installer (no admin rights) or a
zero-footprint portable build. One caveat for the HN crowd: the pre-built
binaries currently carry a self-signed signature until I can afford an EV/OV
certificate — verify SHA256SUMS.txt or build from source.

Repo: https://github.com/Ralle1976/privateshot-studio
```

**Reply prepared** for "why not just paint rectangles by hand?":

```
You can — and for one screenshot you should. The tool is for the repeated,
workflow-shaped case: support teams posting ticket screenshots daily, devs
sharing IDEs with embedded credentials. The learned-patterns layer (F5) exists
precisely because hand-painting the same leaks every day is the step people
start skipping. Also, burn-before-anything-else is enforced in code, not by
convention: the export paths cannot produce an annotated or cropped file from
the unredacted image.
```

---

## 2. r/privacy (English)

**Title:**

```
PrivateShot Studio — offline screenshot redaction for Windows (open source, MIT, zero network)
```

**Body:**

```
I want to share an open-source tool I've been working on: PrivateShot Studio,
a Windows app that finds personal data in screenshots and burns it out of the
pixels — completely offline.

Why this matters: the screenshot you paste into a bug tracker, Slack or a
cloud tool is often the last place anyone looks for leaks, and it's full of
them — customer names, IBANs, API keys, session IDs.

What it does:

- Detects: person names, phone/fax, e-mail, finance (IBAN, tax IDs, API
  secrets), address/birth date, learned patterns (6 layers), plus an opt-in
  IP layer for IPv4/IPv6 literals — off by default, so a build log full of
  1.2.3.4 stays untouched until you switch it on. IPs are online identifiers
  under GDPR Art. 4(1).
- Runs detection locally: Windows OCR + an embedded DistilBERT NER + a layout
  network. No external LLM, no account, no API.
- Enforces "burn → annotate → crop" in code on all export paths — the tool
  cannot produce an annotated or cropped file from the unredacted image.
- Captures to RAM and wipes the buffers (verified), clipboard history is
  protected too, and a File Guard scans images/PDFs/.msg/.eml for PII before
  you send them.

Verifiable offline: the binary's import table contains no network DLLs
(ws2_32, wininet, winhttp, mswsock are absent) and CI tests this. There is no
telemetry, no update phone-home, no account.

License: MIT. Windows 10/11 x64. User-space installer (no admin rights) or
portable zip.

Honest limitations: the accuracy figures I can cite (96.8 % recall / 100 %
precision / 0 false positives) are from a synthetic rendered test corpus, not
real-world screenshots. Printed text only — faces, handwriting and signatures
need the manual mask. Names inside free-form prose are the weak spot. Office
documents and archives are not scanned.

Repo + demo images: https://github.com/Ralle1976/privateshot-studio
```

---

## 3. r/de_EDV (Deutsch)

**Titel:**

```
[Tool-Vorstellung] PrivateShot Studio – Offline-PII-Redaktion für Windows-Screenshots (Open Source, MIT)
```

**Body:**

```
Ich möchte hier ein Open-Source-Tool vorstellen, das ich entwickelt habe:
PrivateShot Studio findet personenbezogene Daten in Screenshots und brennt
sie aus den Pixeln heraus – komplett offline, ohne Cloud, ohne Konto.

Motivation: Support- und IT-Teams posten täglich Screenshots von Tickets,
Bankportalen, IDEs oder Messengern in Tracker und Chats – und genau dort
stecken die Leaks: Kundennamen, IBANs, API-Keys, Session-IDs.

Was es macht:

- Erkennt: Personennamen, Telefon/Fax, E-Mail, Finanzen (IBAN, Steuernummern,
  API-Secrets), Adresse/Geburtsdatum, gelernte Muster (6 Layer) – plus
  opt-in IP-Layer für IPv4/IPv6-Literale (standardmäßig AUS, damit bleiben
  z. B. Build-Logs voller 1.2.3.4 unangetastet). IPs sind Online-Identifi-
  katoren nach DSGVO Art. 4(1).
- Erkennung läuft lokal: Windows-Media.Ocr + eingebetteter DistilBERT NER
  (INT8) + Layout-Netz. Kein externes LLM, keine API, kein Account.
- „Brennen → Annotieren → Croppen" ist im Code auf allen Exportpfaden
  durchgesetzt – die App kann aus dem unredigierten Bild kein annotiertes
  oder beschnittenes Ergebnis erzeugen.
- Capture läuft nur im RAM (Buffer werden verifiziert genullt),
  Clipboard-History ist geschützt, und ein File Guard scannt Bilder/PDFs/
  .msg/.eml auf PII, bevor man sie verschickt.

Offline-Claim ist prüfbar: Die Binary importiert keine Netzwerk-DLLs
(ws2_32, wininet, winhttp, mswsock fehlen in der IAT) und CI testet das.

Ehrliche Grenzen: Die zitierten Messwerte (96,8 % Recall / 100 % Präzision /
0 False Positives) stammen aus einem synthetischen Testkorpus, nicht aus
echten User-Screenshots. Nur gedruckten Text erkannt – Gesichter,
Handschrift, Signaturen brauchen die manuelle Maske. Namen in Fließtext
sind die größte Recall-Lücke. Office-Dokumente und Archive scannt der File
Guard nicht.

MIT-Lizenz, Windows 10/11 x64, User-Space-Installer (kein Admin nötig) oder
Portable-Zip. Hinweis: Signatur ist aktuell self-signed bis zu einem
EV/OV-Zertifikat – SHA256SUMS.txt prüfen oder selbst bauen.

Repo + Demo-Bilder: https://github.com/Ralle1976/privateshot-studio
```

---

## 4. awesome-privacy PR draft

**Target:** `Lissy93/awesome-privacy` (or equivalent). **Section:** screenshot /
data-redaction category as it exists at submission time — check the current
README structure first and place the entry where it fits.

**Entry:**

```
- [PrivateShot Studio](https://github.com/Ralle1976/privateshot-studio) — Offline PII redaction for Windows screenshots: detects names, e-mails, IBANs, API secrets and (opt-in) IP addresses via embedded ONNX models, burns them into the pixels before any export path runs. No network stack linked (CI-verified), RAM-only processing. ⚠️ Accuracy figures are synthetic-corpus only. [MIT][C++]
```

**PR body (summary for the submitter):**

```
Adds PrivateShot Studio to <category>. Open source (MIT), actively maintained,
no network connectivity by design (PE import table verified in CI). Note: the
project's own README states its benchmark figures come from a synthetic test
corpus; the entry carries that caveat so the list stays honest. Demo visuals
are in docs/launch/ of the repo.
```

---

## 5. awesome-windows PR draft

**Target:** `Awesome-Windows/Awesome-Windows` — **Security** / privacy section
(check current structure at submission time).

**Entry:**

```
- [PrivateShot Studio](https://github.com/Ralle1976/privateshot-studio) — Offline PII redaction for Windows screenshots. Detects personal data (names, e-mails, IBANs, API secrets, opt-in IPs) with embedded ONNX models and burns it out before export. No network DLLs linked, RAM-only buffers, user-space installer or portable. [MIT][Free][C++]
```

---

## 6. Facts appendix — every claim, traced

| Claim used above | Source in repo |
|---|---|
| No network DLLs (ws2_32, wininet, winhttp, mswsock absent from PE IAT), CI firewall test | README "Core Guarantees"; CI IAT check |
| RAM-only capture, buffers wiped with RtlSecureZeroMemory, 0x00 verification | README core guarantee |
| Burn → annotate → crop enforced on all 4 export paths | export policy gate (README) |
| Detection stack: Windows.Media.Ocr + embedded DistilBERT NER INT8 + 40-feature layout MLP + 24D System-1 | README line 83 |
| 7 protection layers = 6 standard + opt-in IP layer (IPv4/IPv6, GDPR Art. 4(1)), off by default | README line 77 |
| 96.8 % cold-start recall (30/31), 100 % precision, 0 FP — on held-out **synthetic** split; independent benchmark NOT cited | README line 83 (explicitly says the independent benchmark is not runnable and not cited) |
| Printed text only; faces/handwriting/signatures/stamps manual | README "Known Limitations" |
| Prose recall gap; F5 learning closes it for subsequent matches | README "Known Limitations" |
| File Guard: images, PDFs ≤ 50 pages, .msg, .eml; not Office/archives/EXIF | README "Known Limitations" |
| User-space installer (no admin), portable zip with portable.mode | README release section; `src/native/installer_main.cpp` (HKCU key, `%LOCALAPPDATA%`), `package_portable.py` |
| Self-signed signature until EV/OV cert | README SmartScreen note |
| MIT | README / LICENSE |
| v3.1.0 recommended; v3.0.0 predates 3 privacy fixes (export-doubt gate, ink-growth, IP layer); both tags predate the blur radius that follows the box, which is not released yet | CHANGELOG.md, docs/RELEASE-CHECKLIST.md |
| Demo images rendered by the real test-suite write path, gate-certified | `scripts/render_launch_visuals.py`, `benchmarks/app_capture_schreib_achse.py` |

**Do not say anywhere:**

- "99% accurate" or any real-world accuracy claim (only the synthetic figure,
  always labeled synthetic).
- "independently benchmarked" (the README explicitly says the independent
  benchmark is not runnable and is not cited).
- "blocks every leak" / "guaranteed protection" — the prose gap exists.
- "audited" or "GDPR compliant" as a product statement — the tool *helps*
  with GDPR-relevant redaction; compliance is an organizational outcome.
- "no installation needed" for the installer variant (it installs
  user-space); "zero footprint" only for the portable zip.
