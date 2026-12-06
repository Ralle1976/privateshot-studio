# PrivateShot Studio Wiki

Welcome to the technical documentation for **PrivateShot Studio (`v3.0.0`)** — an offline-first, RAM-only Windows PII redaction and screenshot annotation studio in native C++17 + ONNX Runtime (`CPUExecutionProvider`).

**Quick navigation:**
- **Deutsch / German User Guide:** [Anleitung-Deutsch](Anleitung-Deutsch.md)
- **For Contributors:** [Architecture-and-Code-Map](Architecture-and-Code-Map.md)
- **Release gate & checklist:** [RELEASE-CHECKLIST](../RELEASE-CHECKLIST.md) — GO/NO-GO before a public tag
- **For Security Auditors & GDPR Admins:** [Security-and-GDPR-Verification](Security-and-GDPR-Verification.md)
- **Optional External LLM & Team Knowledge Packs:** [Optional-LFM3-and-Knowledge-Hub](Optional-LFM3-and-Knowledge-Hub.md)

## What Makes PrivateShot Different

| Property | Implementation | How to Verify |
|---|---|---|
| **0 Network DLLs** | `PrivateShot.exe` links no `ws2_32.dll`, `wininet.dll`, `winhttp.dll`, or `mswsock.dll` | `PrivateShot.exe --inspect-resources` & CI Windows Firewall Outbound Block |
| **RAM-only Capture** | Raw BGRA buffers never touch `%TEMP%` or disk; `RtlSecureZeroMemory` + `0x00` byte verification after export/wipe | `PrivateShot.exe --self-test out.png` |
| **Burn -> Annotate -> Crop** | DSGVO redactions burn irreversibly into pixels before vector arrows, text, or flood-fills composite on top | `PrivateShot.exe --test-v3-annotations` (`70/70` checks) |
| **Zero-PII Learning** | Layer A (DPAPI HMAC hashes) stays machine-bound; Layer B (24D weights + `\d` shape rules) transfers safely | `PrivateShot.exe --test-knowledge-pack` |
| **No LLM Required** | Core offline stack (`Windows.Media.Ocr` + DistilBERT INT8 + Layout MLP + 24D System-1) runs standalone | `benchmarks/train_seed_knowledge.py` (`96.8 %` cold-start recall on its held-out synthetic split) |
